// [INPUT]: 从 GitHub 读取正式附件，复用当前站点的已验清单。
// [OUTPUT]: 随同架构的 DMG 发布签名清单。失败时原站保持可用。
// [POS]: systemd 每五分钟运行一次，只写自己的状态目录。
// [PROTOCOL]: Update this header on change, then check AGENTS.md
import {createHash} from 'node:crypto'
import assert from 'node:assert/strict'
import {mkdirSync,writeFileSync,chmodSync,existsSync,mkdtempSync,readFileSync,readlinkSync,renameSync,rmSync,symlinkSync,unlinkSync} from 'node:fs'
import {join,resolve} from 'node:path'
import {fileURLToPath} from 'node:url'
import {isDeepStrictEqual} from 'node:util'
import {listReleases,resolvePlatforms} from './github.mjs'
import {template,render} from './build.mjs'

function point(dir,name,target) {
  const tmp=join(dir,name+'.new')
  try { unlinkSync(tmp) } catch (e) { if (e.code!=='ENOENT') throw e }
  symlinkSync(target,tmp)
  renameSync(tmp,join(dir,name))
}

// 清单必须来自对应正式安装包的同一条发布。客户端另行验签。
export async function appcasts(platforms,releases,request=fetch) {
  const feeds=new Map()
  for (const p of platforms) {
    if (!p.url || !p.id.startsWith('mac-')) continue
    const name=p.id==='mac-arm64'?'macos-arm64.xml':'macos-x86_64.xml'
    const release=releases.find(r=>r.tag_name===p.tag && !r.draft && !r.prerelease)
    const asset=release?.assets.find(a=>a.name===name && a.state==='uploaded')
    if (!asset) {
      assert(p.version.localeCompare('1.1.3','en',{numeric:true})<0,'缺少更新清单 '+name)
      continue
    }
    const url=new URL(name,p.url).href
    assert(asset.browser_download_url===url && asset.size>0 && asset.size<=262144,'清单元数据错误')
    const response=await request(url,{signal:AbortSignal.timeout(30000)})
    assert(response.status===200 && response.url.startsWith('https:'),'清单下载失败')
    const parts=[]
    let bytes=0
    for await (const chunk of response.body) {
      bytes+=chunk.length
      assert(bytes<=asset.size,'清单超长')
      parts.push(chunk)
    }
    const data=Buffer.concat(parts)
    assert(bytes===asset.size && 'sha256:'+createHash('sha256').update(data).digest('hex')===asset.digest,'清单摘要不符')
    assert(data.includes('sparkle-signatures:') && data.includes('url="'+p.url+'"'),'清单与下载地址不符')
    feeds.set(name,data)
  }
  return feeds
}

function publish(dir,manifest,feeds) {
  const next=mkdtempSync(join(dir,'site-'))
  const current=join(dir,'current')
  const previous=join(dir,'previous')
  const retired=existsSync(previous) && readlinkSync(previous)
  try {
    render(manifest,next)
    if (feeds.size) mkdirSync(join(next,'updates'))
    for(const [name,data] of feeds) writeFileSync(join(next,'updates',name),data)
    chmodSync(next,0o755)
    if (existsSync(current)) point(dir,'previous',readlinkSync(current))
    point(dir,'current',next)
  } catch (error) {
    rmSync(next,{recursive:true,force:true})
    throw error
  }
  if (retired && retired!==readlinkSync(previous) && retired!==next &&
      retired.startsWith(dir+'/site-') && /^site-[a-zA-Z0-9]{6}$/.test(retired.slice(dir.length+1))) {
    rmSync(retired,{recursive:true})
  }
}

export async function sync(dir,{load=listReleases,check,loadFeeds=appcasts,refresh=false}={}) {
  const file=join(dir,'current/release.json')
  const old=existsSync(file) ? JSON.parse(readFileSync(file,'utf8')) : null
  const releases=await load()
  const {manifest,errors}=await resolvePlatforms(template,releases,old,check)
  const changed=refresh || !isDeepStrictEqual(manifest,old)
  if (changed) publish(dir,manifest,await loadFeeds(manifest.platforms,releases))
  console.log(changed?'已更新':'无变化',manifest.platforms.map(p=>p.id+'='+(p.version||'待发布')).join(' '))
  if (errors.length) throw new Error('部分附件校验失败，下次重试 '+errors.join(', '))
  return manifest
}

if (fileURLToPath(import.meta.url)===resolve(process.argv[1])) {
  await sync(process.env.STATE_DIRECTORY,{refresh:process.argv.includes('--refresh')})
}
