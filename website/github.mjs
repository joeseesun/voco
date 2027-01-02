// [INPUT]: 读取 joeseesun/voco 的公开 Releases 与已验证的平台清单。
// [OUTPUT]: 隔离 Linux 标签并单独核验 Windows 增量包。按平台选择正式安装包，流式校验新附件，保留其他平台的可用版本。
// [POS]: 只读 GitHub，不上传、不执行安装包，不接收仓库凭据。
// [PROTOCOL]: Update this header on change, then check AGENTS.md
import {createHash} from 'node:crypto'
import assert from 'node:assert/strict'

export const repo = 'joeseesun/voco'
const endpoint = 'https://api.github.com/repos/'+repo+'/releases'
const stable = /^(?:voco[-_])?v?(\d+\.\d+\.\d+(?:\.\d+)?)$/i
const boundary = token => new RegExp('(?:^|[._-])(?:'+token+')(?:[._-]|$)','i')
const arm = boundary('arm64|aarch64|apple[-_]?silicon')
const intel = boundary('x86[-_]64|amd64|x64|intel')
const windows = boundary('win(?:dows)?(?:32|64)?')
const mac = boundary('mac(?:os|osx)?|darwin|osx')
const exclude = boundary('debug|test|nightly|alpha|beta|rc|preview|delta|patch|update[r]?|symbols|source|linux|android|ios|unsigned|universal2?|cli|portable-src')

// 发布者可以先发一种架构，之后向同一个标签补传其他附件。
export function platform(name, version) {
  if (name==="Voco-"+version+"-linux-x64.deb") return "linux-x64"
  if (!/^voco[._-][\w.-]+\.(dmg|pkg|exe|msi|zip)$/i.test(name) || exclude.test(name)) return
  const embedded = name.match(/(?:^|[-_.])v?(\d+\.\d+\.\d+(?:\.\d+)?)(?=[-_.]|$)/i)
  if (embedded && embedded[1] !== version) return
  const ext = name.split('.').pop().toLowerCase()
  const isArm = arm.test(name), isIntel = intel.test(name)
  if (['exe','msi','zip'].includes(ext)) {
    if (mac.test(name) || (ext==='zip' && !windows.test(name))) return
    if (isArm || boundary('x86(?![-_]64)|ia32|win32').test(name)) return
    return 'windows'
  }
  if (windows.test(name) || isArm === isIntel) return
  return isArm ? 'mac-arm64' : 'mac-x64'
}

export async function listReleases(request=fetch) {
  const releases=[]
  // 不用 latest，避免没有补齐各个平台的安装包时丢失较早的下载入口。
  for (let page=1; ;page++) {
    const r=await request(endpoint+'?per_page=100&page='+page,{
      headers:{Accept:'application/vnd.github+json','User-Agent':'Voco-Release-Sync'},
      signal:AbortSignal.timeout(30000), redirect:'error'
    })
    if (!r.ok) throw new Error('GitHub Releases HTTP '+r.status)
    const batch=await r.json()
    assert(Array.isArray(batch) && batch.every(r=>typeof r.draft==='boolean' &&
      typeof r.prerelease==='boolean' && typeof r.tag_name==='string' && Array.isArray(r.assets)),
      'GitHub 返回的发布数据不完整')
    releases.push(...batch)
    if (!/rel="next"/.test(r.headers.get('link') || '')) return releases
    // 四种安装包已齐时不再读取更早的发布页。
    if (new Set(candidates(releases).map(row=>row.key)).size===4) return releases
    assert(page<4,'超过单轮分页预算，保留当前官网并检查 GitHub 限额')
  }
}

function candidates(releases) {
  const rows=[]
  const priority={deb:0,dmg:0,pkg:1,exe:0,msi:1,zip:2}
  for (const r of releases) {
    const linux=/^linux-v(\d+\.\d+\.\d+)$/.exec(r.tag_name)
    const version=linux?.[1] ?? stable.exec(r.tag_name)?.[1]
    if (!version || r.draft || r.prerelease || !Date.parse(r.published_at)) continue
    for (const asset of r.assets) {
      const {id,name,size,state,digest,browser_download_url:url}=asset
      if (state!=='uploaded' || !Number.isSafeInteger(id) || !Number.isSafeInteger(size) || size<=0) continue
      const key=platform(name,version)
      if ((key==='linux-x64')!==Boolean(linux)) continue
      if (!key || url!=='https://github.com/'+repo+'/releases/download/'+r.tag_name+'/'+name) continue
      if (digest && !/^sha256:[a-f0-9]{64}$/i.test(digest)) continue
      const format=name.split('.').pop().toLowerCase()
      rows.push({key,format,rank:priority[format]*2+Number(!name.includes(version)),
        version,tag:r.tag_name,build:id,url,bytes:size,sha256:digest?.slice(7).toLowerCase()})
    }
  }
  return rows.sort((a,b)=>b.version.localeCompare(a.version,'en',{numeric:true}) ||
    a.rank-b.rank || b.build-a.build)
}

export async function verify(asset, request=fetch) {
  const res=await request(asset.url,{signal:AbortSignal.timeout(300000)})
  assert(res.status===200 && res.url.startsWith('https:') &&
    !/text\/html/i.test(res.headers.get('content-type')||''),'附件不可下载')
  const hash=createHash('sha256')
  let bytes=0
  for await (const chunk of res.body) {
    bytes+=chunk.length
    assert(bytes<=asset.bytes,'附件超出声明大小')
    hash.update(chunk)
  }
  const digest=hash.digest('hex')
  assert(bytes===asset.bytes && (!asset.sha256 || digest===asset.sha256),'附件长度或 SHA-256 不符')
  return digest
}

export async function resolvePlatforms(template,releases,previous,check=verify) {
  const rows=candidates(releases)
  const errors=[]
  const platforms=await Promise.all(template.platforms.map(async base=>{
    const old=previous?.platforms.find(p=>p.id===base.id)
    const choices=rows.filter(row=>row.key===base.id)
    const known=row=>old?.build===row.build && old.url===row.url && old.bytes===row.bytes &&
      /^[0-9a-f]{64}$/.test(old.sha256) && (!row.sha256 || row.sha256===old.sha256)
    for (const row of choices) {
      const {key,rank,...asset}=row
      if (known(row)) return {...base,...asset,sha256:old.sha256}
      try {
        asset.sha256=await check(asset)
        return {...base,...asset}
      } catch (e) {
        errors.push(key+' '+asset.tag+' '+e.message)
        // 不把已被撤下的旧 URL 重新挂到网站。
        if (choices.some(known)) return {...old}
        if (choices.indexOf(row)>=1) break
      }
    }
    return base
  }))
  const win=platforms.find(p=>p.id==='windows')
  if(win?.url) {
    const old=previous?.platforms.find(p=>p.id==='windows')?.patch
    delete win.patch
    const name='Voco-'+win.version+'-windows-x64-patch.exe'
    const url='https://github.com/'+repo+'/releases/download/'+win.tag+'/'+name
    const patch=releases.find(r=>r.tag_name===win.tag && !r.draft && !r.prerelease)?.assets.find(a=>
      a.name===name && a.browser_download_url===url && a.state==='uploaded' &&
      Number.isSafeInteger(a.id) && Number.isSafeInteger(a.size) && a.size>0 &&
      a.size<=win.bytes*0.9 && /^sha256:[a-f0-9]{64}$/.test(a.digest))
    if(patch) {
      const item={url,build:patch.id,bytes:patch.size,sha256:patch.digest.slice(7)}
      try {
        if(old?.build!==item.build || old.url!==url || old.bytes!==item.bytes || old.sha256!==item.sha256)
          assert.equal(await check(item),item.sha256)
        win.patch=item
      } catch(e) {
        errors.push('Windows 增量包 '+e.message)
      }
    }
  }
  return {manifest:{...template,platforms},errors}
}
