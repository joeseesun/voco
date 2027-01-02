// [INPUT]: 合成发布列表、下载字节和隔离的临时站点。
// [OUTPUT]: 覆盖 Linux 安装说明、独立标签、错包与撤回。验证全部演示和两端截图、锚点、缓存与文字版。检查 1.1.6 的安装包未签名提示。验证自定义快捷键说明随版本回退。校验三端同版、Windows 升级和降级、选中改写快捷键与撤包提示。验证多平台选择、附件校验、缓存及撤包回退。
// [POS]: 仅供 node --test 使用，不发布任何测试附件。
// [PROTOCOL]: Update this header on change, then check AGENTS.md
import test from 'node:test'
import assert from 'node:assert/strict'
import {mkdtempSync,readFileSync,readlinkSync,rmSync} from 'node:fs'
import {tmpdir} from 'node:os'
import {join} from 'node:path'
import {createHash} from 'node:crypto'
import {platform,listReleases,resolvePlatforms,verify} from './github.mjs'
import {template} from './build.mjs'
import {sync as publish,appcasts} from './sync.mjs'
const sync=(dir,opts)=>publish(dir,{loadFeeds:async()=>new Map(),...opts})

process.argv.push('--analytics-outage')
const sha=createHash('sha256').update('abc').digest('hex')
const arm='macos-arm64.dmg',intel='macos-x86_64.dmg',win='windows-x86_64.zip'
let id=1
function release(v,...suffixes) {
  const tag_name='v'+v
  return {tag_name,draft:false,prerelease:false,published_at:'2027-01-01T00:00:00Z',
    assets:suffixes.map(s=>{
      const name='Voco-'+v+'-'+s
      return {name,id:id++,size:3,state:'uploaded',digest:'sha256:'+sha,
        browser_download_url:'https://github.com/joeseesun/voco/releases/download/'+tag_name+'/'+name}
    })}
}
function response(text='abc',status=200) {
  const r=new Response(text,{status})
  Object.defineProperty(r,'url',{value:'https://release-assets.githubusercontent.com/test'})
  return r
}
const check=asset=>verify(asset,async()=>response())
const versions=m=>m.platforms.map(p=>p.version)
test('识别两种 Mac 安装包和 Windows 安装程序，排除补丁、混合架构及错版',()=>{
  const cases={
    'Voco-1.0.0-macos-arm64.dmg':'mac-arm64',
    'Voco-1.0.0-macos-x86_64.dmg':'mac-x64',
    'Voco_1.0.0_aarch64.dmg':'mac-arm64',
    'Voco-Apple-Silicon.dmg':'mac-arm64',
    'Voco-Intel.pkg':'mac-x64',
    'Voco-Setup-1.0.0.exe':'windows',
    'Voco-win-x64.msi':'windows',
    'Voco-1.0.0-windows-x86_64.zip':'windows'
  }
  for (const [name,expected] of Object.entries(cases)) assert.equal(platform(name,'1.0.0'),expected,name)
  for (const bad of ['Voco.dmg','OtherApp-arm64.dmg','Voco-mac-x64.zip','Voco-arm64-x64.dmg',
    'Voco-1.1.0-arm64.dmg','Voco-x64.dmg.sha256','Voco-1.0.0-macos-x64.delta',
    'Voco-win-x64-patch.zip','Voco-setup-debug.exe','Voco-win-arm64.zip','Voco-Symbols.zip']) {
    assert.equal(platform(bad,'1.0.0'),undefined,bad)
  }
})
test('分页读取，接口异常或无效对象不会当作空列表',async()=>{
  const mock=async url=>url.endsWith('=1')?Response.json([release('2.0.0',arm)],{headers:{Link:'<next>; rel="next"'}}):Response.json([release('1.0.0',intel)])
  assert.equal((await listReleases(mock)).length,2)
  await assert.rejects(listReleases(async()=>response('',403)),/403/)
  await assert.rejects(listReleases(async()=>Response.json([{}])))
})
test('下载地址、大小、摘要和上传状态均参与判断',async()=>{
  const r=release('1.0.0',arm,intel,win)
  const asset={url:'https://github.com/',bytes:3,sha256:sha}
  assert.equal(await check(asset),sha)
  await assert.rejects(verify(asset,async()=>response('abd')))
  await assert.rejects(verify(asset,async()=>response('a')))
  await assert.rejects(verify(asset,async()=>response('abc',404)))
  r.assets[0].browser_download_url='https://example.org/a'
  r.assets[1].state='starter'
  r.assets[2].size=0
  assert.deepEqual(versions((await resolvePlatforms(template,[r],null,check)).manifest),[null,null,null,null])
})
test('单平台发版、同标签补包、跨版本保留、撤包、断网及部分失败',async t=>{
  const dir=mkdtempSync(join(tmpdir(),'voco-sync-'))
  t.after(()=>rmSync(dir,{recursive:true,force:true}))
  const get=name=>readFileSync(join(dir,'current',name),'utf8')
  const current=()=>readlinkSync(join(dir,'current'))
  const first=release('1.0.0',arm)
  const list=[first,{...release('3.0.0',win),draft:true},{...release('4.0.0',intel),prerelease:true},release('5.0.0-beta',win)]
  let checks=0
  const run=()=>sync(dir,{load:async()=>list,check:async a=>{checks++;return check(a)}})
  assert.deepEqual(versions(await run()),['1.0.0',null,null,null])
  const before=current()
  await run()
  assert.equal(checks,1)
  assert.equal(current(),before)
  first.assets.push(...release('1.0.0',intel).assets)
  assert.deepEqual(versions(await run()),['1.0.0','1.0.0',null,null])
  list.push(release('1.10.0',win),release('1.9.0',win))
  assert.deepEqual(versions(await run()),['1.0.0','1.0.0','1.10.0',null])
  const next=release('1.11.0',arm,intel)
  next.assets[0].digest='sha256:'+'0'.repeat(64)
  list.push(next)
  await assert.rejects(run(),/校验失败/)
  assert.deepEqual(versions(JSON.parse(get('release.json'))),['1.0.0','1.11.0','1.10.0',null])
  for (const file of ['index.html','llms.txt','index.md','llms-full.txt']) {
    assert.ok(get(file).includes(first.assets[0].browser_download_url))
    assert.ok(get(file).includes(next.assets[1].browser_download_url))
    assert.ok(!get(file).includes(next.assets[0].browser_download_url))
  }
  next.assets[0].digest='sha256:'+sha
  assert.deepEqual(versions(await run()),['1.11.0','1.11.0','1.10.0',null])
  const last=current()
  await assert.rejects(sync(dir,{load:async()=>{throw Error('GitHub Releases HTTP 404')}}))
  assert.equal(current(),last)
  list.pop()
  assert.deepEqual(versions(await run()),['1.0.0','1.0.0','1.10.0',null])
  list.length=0
  assert.deepEqual(versions(await run()),[null,null,null,null])
})

test('Windows 首发保留两套 Mac 下载并提供独立安装指引',async t=>{
  const dir=mkdtempSync(join(tmpdir(),'voco-windows-'))
  t.after(()=>rmSync(dir,{recursive:true,force:true}))
  const list=[release('1.1.1','windows-x64.exe'),release('1.1.0',arm,intel)]
  const run=()=>sync(dir,{load:async()=>list,check:async()=>sha})
  const get=name=>readFileSync(join(dir,'current',name),'utf8')
  const result=await run()
  assert.deepEqual(result.platforms.map(p=>p.version),['1.1.0','1.1.0','1.1.1',null])
  for (const file of ['index.html','index.md','llms-full.txt']) {
    assert.match(get(file),/右 Ctrl/)
    assert.match(get(file),/Voco-1\.1\.1-windows-x64\.exe/)
  }
  assert.match(get('index.html'),/未签名/)
  list.unshift(release('1.1.2','windows-x64.exe','windows-x64-patch.exe'))
  list[0].assets[0].size=20
  const latest=await run()
  assert.deepEqual(latest.platforms.map(p=>p.version),['1.1.0','1.1.0','1.1.2',null])
  for(const file of ['index.html','index.md','llms-full.txt']){
    assert.match(get(file),/Ctrl \+ Alt \+ E 改写选文、/)
    assert.match(get(file),/Ctrl \+ Alt \+ Y/)
    assert.match(get(file),/Whisper tiny/)
    assert.match(get(file),/每 6 小时/)
    assert.match(get(file),/从 1\.1\.1 增量升级/)
    assert.match(get(file),/1\.1\.2-windows-x64-patch\.exe/)
  }
  list[0].assets.pop()
  await run()
  assert.doesNotMatch(get('index.html'),/增量包 SHA-256|patch\.exe/)
  assert.match(get('index.html'),/1\.1\.2-windows-x64\.exe/)
  assert.match(get('index.html'),/未签名/)
  list.unshift(release('1.1.4',arm,intel,'windows-x64.exe'))
  const unified=await run()
  assert.deepEqual(unified.platforms.map(p=>p.version),['1.1.4','1.1.4','1.1.4',null])
  for(const file of ['index.html','index.md','llms.txt','llms-full.txt']){
    assert.equal(get(file).match(/未签名/g)?.length,1)
    if(file!=='llms.txt'){
      assert.match(get(file),/双击右 Option/)
      assert.match(get(file),/双击右 Ctrl/)
    }
    for(const p of unified.platforms.filter(p=>p.url)) assert.ok(get(file).includes(p.url))
  }
  for (const version of ['1.1.5','1.1.6']) {
    list.unshift(release(version,arm,intel,'windows-x64.exe','windows-x64-patch.exe'))
    const withPatch=await run()
    assert.equal(withPatch.platforms[2].version,version)
    for(const file of ['index.html','index.md','llms.txt','llms-full.txt']){
      assert.equal(get(file).match(/未签名/g)?.length,1)
      assert.ok(get(file).includes(withPatch.platforms[2].url))
      if (file!=='llms.txt') {
        assert.match(get(file),/语音识别 ASR/)
        assert.match(get(file),/mcp --read-only/)
      }
    }
    list.shift()
  }
  list.shift()
  list.shift()
  await run()
  assert.doesNotMatch(get('index.html'),/双击右 Ctrl|双击右 Option|Ctrl \+ Alt \+ Y/)
  list.shift()
  await run()
  assert.doesNotMatch(get('index.html'),/未签名|右 Ctrl/)
})

test('Mac 清单按架构原样发布，缺件、摘要错误与错包不切站',async t=>{
  const dir=mkdtempSync(join(tmpdir(),'voco-feed-'))
  t.after(()=>rmSync(dir,{recursive:true,force:true}))
  const item=release('1.1.3',arm,intel,'macos-arm64.xml','macos-x86_64.xml')
  const files=new Map()
  for (const i of [0,1]) {
    const file=item.assets[i+2]
    file.name=file.name.replace("Voco-1.1.3-","")
    file.browser_download_url=new URL(file.name,item.assets[i].browser_download_url).href
    const body='url="'+item.assets[i].browser_download_url+'" <!-- sparkle-signatures: -->'
    file.size=body.length
    file.digest='sha256:'+createHash('sha256').update(body).digest('hex')
    files.set(file.browser_download_url,body)
  }
  const run=()=>publish(dir,{load:async()=>[item],check:async()=>sha,refresh:true,
    loadFeeds:(p,r)=>appcasts(p,r,async url=>response(files.get(url)))})
  await run()
  const current=join(dir,'current')
  const old=readlinkSync(current)
  for (const file of item.assets.slice(2)) {
    assert.equal(readFileSync(join(current,'updates',file.name),'utf8'),files.get(file.browser_download_url))
  }
  const last=item.assets.pop()
  await assert.rejects(run(),/缺少更新清单/)
  item.assets.push({...last,digest:'sha256:'+sha})
  await assert.rejects(run(),/清单摘要不符/)
  const wrong=files.get(item.assets[2].browser_download_url)
  files.set(last.browser_download_url,wrong)
  Object.assign(item.assets[3],{size:wrong.length,digest:item.assets[2].digest})
  await assert.rejects(run(),/清单与下载地址不符/)
  assert.equal(old,readlinkSync(current))
})

test('每项亮点可切动图、静帧和两端截图，文本版链接与网页一致',async t=>{
  const {groups}=await import('./features.mjs')
  const dir=mkdtempSync(join(tmpdir(),'voco-guide-'))
  t.after(()=>rmSync(dir,{recursive:true,force:true}))
  await sync(dir,{load:async()=>[],check:async()=>sha})
  const read=file=>readFileSync(join(dir,'current',file))
  const html=read('index.html').toString()
  const docs=read('index.md').toString()
  const sw=read('sw.js').toString()
  const ids=[...html.matchAll(/\bid="([^"]+)"/g)].map(match=>match[1])
  assert.equal(ids.length,new Set(ids).size)
  for(const [,anchor] of html.matchAll(/href="#([^"]+)"/g)) assert.ok(ids.includes(anchor),anchor)
  const items=groups.flatMap(group=>group[3])
  assert.equal(new Set(items.map(row=>row[0])).size,items.length)
  for(const [clip,screen,name,description] of items) {
    assert.ok(html.includes('data-clip="'+clip+'" data-screen="'+screen+'"'))
    assert.ok(html.includes(name) && html.includes(description) && docs.includes(description))
    const gif='media/demo-'+clip+'.gif'
    const data=read(gif)
    assert.equal(data.toString('ascii',0,6),'GIF89a')
    assert.ok(data.includes('NETSCAPE2.0') && data.indexOf(Buffer.from([33,249,4])) !== data.lastIndexOf(Buffer.from([33,249,4])))
    assert.ok(docs.includes(gif) && !sw.includes(gif))
    for(const path of ['demo-'+clip,screen,'win-'+screen]) {
      const file='media/'+path+'.webp'
      assert.equal(read(file).toString('ascii',8,12),'WEBP')
      assert.ok(sw.includes(file))
      if(!path.startsWith('demo-')) assert.ok(docs.includes(file))
    }
  }
})

test('独立 Linux 标签只接受同版 DEB，不覆盖其他桌面包',async t=>{
  const dir=mkdtempSync(join(tmpdir(),'voco-linux-'))
  t.after(()=>rmSync(dir,{recursive:true,force:true}))
  const desktop=release('1.1.5',arm,intel,win,'linux-x64.deb')
  const linux=release('1.1.6',arm,win,'linux-x64.tar.gz','linux-arm64.deb','linux-x64.deb')
  linux.tag_name='linux-v1.1.6'
  for(const a of linux.assets) a.browser_download_url=a.browser_download_url.replace('/v1.1.6/','/linux-v1.1.6/')
  const list=[desktop,linux]
  const run=()=>sync(dir,{load:async()=>list,check})
  const page=()=>readFileSync(join(dir,'current','index.html'),'utf8')
  const result=await run()
  assert.deepEqual(versions(result),['1.1.5','1.1.5','1.1.5','1.1.6'])
  assert.equal(result.platforms[3].url,linux.assets.at(-1).browser_download_url)
  assert.match(page(),/voco --toggle.*eSpeak NG/)
  assert.ok(page().includes(result.platforms[3].url))
  assert.match(page(),/Wayland/)
  assert.equal(platform('Voco-1.1.5-linux-x64.deb','1.1.6'),undefined)
  list.pop()
  assert.deepEqual(versions(await run()),['1.1.5','1.1.5','1.1.5',null])
  assert.doesNotMatch(page(),/linux-v1\.1\.6/)
})
