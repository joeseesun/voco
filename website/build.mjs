// [INPUT]: 读取官网模板、可选的本地介绍片、展示素材与 github.mjs 校验后的清单。
// [OUTPUT]: 说明 Linux 离线听写与桌面限制。按平台版本介绍标注快捷键。网页与文本共用 Windows 1.1.1 至 1.1.5 的未签名提示和选中改写说明。导出 render，同步生成网页、清单、离线缓存和 Markdown。
// [POS]: 本地预览和定时同步共用渲染入口。
// [PROTOCOL]: Update this header on change, then check AGENTS.md
import {existsSync,readFileSync,writeFileSync,mkdirSync,cpSync,rmSync,readdirSync} from 'node:fs'
import {createHash} from 'node:crypto'
import {dirname,join,resolve} from 'node:path'
import {verify} from './github.mjs'
import assert from 'node:assert/strict'
import {fileURLToPath} from 'node:url'
const here=dirname(fileURLToPath(import.meta.url))
const base='https://voco.qiaomu.ai'
const read = path=>readFileSync(join(here,path),'utf8')
const hash = data=>createHash('sha256').update(data).digest('hex')
const esc = s=>s.replaceAll('&','&amp;').replaceAll('"','&quot;').replaceAll('<','&lt;')
export const template=JSON.parse(read('release.json'))
export function render(manifest,out) {
  const {platforms}=manifest
  assert.deepEqual(platforms.map(p=>p.id),['mac-arm64','mac-x64','windows','linux-x64'])
  for (const p of platforms) {
    if ([p.version,p.build,p.url,p.bytes,p.sha256].every(x=>x===null)) continue
    assert(p.build && /^https:\/\//.test(p.url) && /^[0-9.]+$/.test(p.version))
    assert(Number.isSafeInteger(p.bytes) && p.bytes>0 && /^[a-f0-9]{64}$/.test(p.sha256))
  }
  const umami=process.env.VOCO_UMAMI_ID
  if(umami) assert(/^[0-9a-f]{8}-[0-9a-f]{4}-4[0-9a-f]{3}-[89ab][0-9a-f]{3}-[0-9a-f]{12}$/i.test(umami))
  else assert(process.argv.includes('--analytics-outage'),'Umami ID 缺失。共享服务故障期间显式使用 --analytics-outage。')
  const guide=[
   ['dictate','按住说话，松开输入','把光标放进输入框，按住右 Option 说话，松开结束。也能改用鼠标侧键，或按一下开始、再按一下结束。'],
   ['voice','在本机识别语音','在「语音识别」选择离线识别。备好模型后，普通听写可以断网使用。也可以自行配置云端识别服务。'],
   ['translate','说中文，输入另一种语言','先配置文本 API，选择目标语言。按 Shift + 右 Option 说话，再按一次输入译文。录音时可以临时换语言。'],
   ['dictionary','让专有名词写对','把常见的错词和正确写法配成一对，再填上 GitHub 这样的英文拼写。保存并启用词典，或为不同应用指定词典。'],
   ['tts','选中文字，听它读出来','选中文字后按 ⌥ R，再按一次停止。没选文字时朗读最近一条终稿。首次备好音色后可以离线朗读。']
  ]
  const windows=platforms.find(p=>p.id==='windows' && p.url)
  const signatureHint=p=>p.id==='windows' && ['1.1.1','1.1.2','1.1.3','1.1.4','1.1.5'].includes(p.version)
    ? '未签名 · 安装前请核对 SHA-256' : ''
  const enhanced=windows && windows.version.split('.').reduce((n,v)=>1000*n+Number(v),0)>=1001002
  const patch=windows?.patch
  const upgrade=windows?.version==='1.1.2'?'从 1.1.1 增量升级':'增量升级'
  const patchLink=patch?'<div class="agent"><small>已安装 Windows 版？ <a class="releases" href="'+esc(patch.url)+'">'+upgrade+' · '+(patch.bytes/1048576).toFixed(1)+' MB</a>　请先退出 Voco，再安装到原目录。</small><details><summary>增量包 SHA-256</summary><code style="overflow-wrap:anywhere">'+patch.sha256+'</code></details></div>':''
  const customKeys=p=>p.url && p.version.localeCompare('1.1.4','en',{numeric:true})>=0
  const shortcuts=[]
  if(platforms.some(p=>p.id.startsWith('mac-') && customKeys(p)))
    shortcuts.push('Mac 默认单按左 Option 标注，右 Option 听写。有标注时，双击左 Option 清屏，双击右 Option 复制标注所在的整屏。')
  if(windows && customKeys(windows))
    shortcuts.push('Windows 默认单按左 Ctrl 标注，右 Ctrl 听写。有标注时，双击左 Ctrl 清屏，双击右 Ctrl 复制标注所在的整屏。')
  const faq=[
   ...(shortcuts.length ? [['如何自定义标注快捷键？',shortcuts.join('')+'在「输入方式 → 更多快捷键」可以换键或关闭。单按和双击可以共用一个键。截图会包含同屏的其他内容，分享前请检查。']] : []),
   ['第一次使用 Mac 版，需要哪些权限？','听写需要麦克风，向其他应用输入文字和读取选区需要辅助功能权限。请根据系统提示为 Voco 授权。可以先在备忘录里试一句。'],
   ['语音和文字会上传吗？','使用本机离线识别和本机整理时，普通听写留在电脑上。云端识别会发送音频，云端朗读会发送正文。翻译和 AI 改写会将本次所需的文字交给你配置的服务。'],
   ['收纳篮和最近输入有什么区别？','最近输入默认在退出时清除。主动收进篮子的文字会单独以明文保存在本机，退出后仍可使用。可以逐条移除，也可以清空。'],
   ['怎么判断我的 Mac 该装哪个版本？','打开苹果菜单，选择「关于本机」。看到 Apple M 系列芯片就选 Apple Silicon，看到 Intel 处理器就选 Intel。'],
   ...(platforms.some(p=>p.id==='linux-x64' && p.url)?[
    ['Linux 版怎么使用？','在 Ubuntu 24.04 x86_64 安装 DEB 后打开 Voco，点击「开始听写」。X11 按 Ctrl + Alt + 空格开始，再按一次结束，默认通过剪贴板粘贴。Wayland 可在系统设置里给 voco --toggle 分配快捷键，听写后手动复制。首版支持本机听写、纠错词典和最近输入，暂不含在线 AI、标注、翻译与朗读。']
   ]:[]),
   ...(windows?[
    ['Windows 版怎么开始听写？','在 Windows 10 或 11 的 x64 电脑上安装 EXE，允许桌面应用使用麦克风。打开记事本，按住右 Ctrl 说话，松开输入。SenseVoice 随安装包提供，普通听写可以断网使用。关闭设置窗口后，单击托盘里的 V 可重新打开。'],
    ...(enhanced?[
      ['Windows 版怎么更新？','1.1.1 需要先从托盘退出 Voco，手动安装到原目录。增量包会复用原有模型，首次安装或模型有变请下载完整包。1.1.2 起默认启动时和每 6 小时检查一次，验证更新清单签名后自动下载，退出时安装。增量下载或校验失败会改下完整包。在「关于」可检查更新、关闭自动下载、跳过或立即重启。'],
      ['Windows 版的快捷键有哪些？','听写时按 Tab 收纳，Esc 取消。Alt + R 朗读，可在「朗读」里改键。在「输入方式 → 写作快捷键」按需开启 Ctrl + Alt + E 改写选文、Ctrl + Alt + T 翻译输入、Ctrl + Alt + Y 预览选文翻译、Ctrl + Alt + V 重贴。改写和翻译要先配置 AI。'],
      ['Windows 上怎么用收纳篮和标注？','在任一屏幕右边缘稍停，单击篮子展开。按住一条文字拖出，或拖动「全部复制」按收纳顺序插入所有文字。双击语音标注改字，按 Enter 保存，右键换色或切换箭头。'],
      ['Windows 上可以离线听写和朗读吗？','安装包自带 SenseVoice，另可下载 TinyASR 中文、英文或 Whisper tiny 或 small。默认用 Windows 系统语音朗读，也可试听并启用云端音色。云端朗读会发送正文。本机 AI 工具是否联网取决于工具配置。']
    ]:[['Windows 版的快捷键有哪些？','听写时按 Tab 收纳本句，按 Esc 取消。Alt + R 使用系统音色朗读选中文字。需要改写、翻译或重贴时，在「输入方式 → 写作快捷键」分别开启 Ctrl + Alt + E、T 或 V。改写和翻译需要配置 AI 服务。']])
   ]:[['Windows 版在哪里下载？','此页会在 Windows 正式包发布并通过校验后显示下载链接。']])
  ]
  const count=platforms.filter(p=>p.url).length
  const status=count===platforms.length?'请选择适合你电脑的安装包。':count?'各平台独立更新，点击下载对应的正式版。':'正式版将在 GitHub 发布后自动显示。'
  const demos={shelf:'从收纳篮拖出一句话到输入框',mark:'给报名表添加语音标注并移动文字'}
  let html=read('index.html')
  for(const [key,title] of Object.entries(demos)) {
    html=html.replace('<!-- '+key+' -->',`<figure><button data-view class="frame" aria-label="放大演示 · ${title}"><img loading="lazy" src="/media/${key}.webp" alt="${title}"></button><figcaption><button data-toggle>播放动图</button><button data-view><svg><use href="#expand"/></svg>放大查看</button></figcaption></figure>`)
  }
  html=html.replace('<!-- CHOICES -->', guide.map(([src,title,desc],i)=>`<button data-src="${src}" aria-expanded="${!i}" aria-controls="tip-${i}">${title}</button><p id="tip-${i}" ${i?'hidden':''}>${desc}</p>`).join('\n'))
  .replace('<!-- STATUS -->',status)
  .replace('<!-- PATCH -->',patchLink)
  .replace('<!-- PLATFORMS -->',platforms.map(p=>`<article><h3>${esc(p.name)}</h3><p>${esc(p.hint)}</p>`+
  (p.url?`<a class="btn black" href="${esc(p.url)}"><svg aria-hidden="true"><use href="#arrow"/></svg>下载 ${p.version}</a><small>${p.url.split('.').pop().toUpperCase()} · ${(p.bytes/1048576).toFixed(1)} MB</small>${signatureHint(p)?'<small>'+signatureHint(p)+'</small>':''}<details><summary>SHA-256</summary><code>${p.sha256}</code></details>`:'<span>暂未发布</span>')+'</article>').join('\n'))
  .replace('<!-- FAQ -->',faq.map(([title,desc])=>`<details><summary>${title}</summary><p>${desc}</p></details>`).join('\n'))
  .replace('<!-- TRACKER -->',umami?`<script defer src="https://umami.qiaomu.ai/script.js" data-domains="voco.qiaomu.ai" data-website-id="${umami}"></script>`:'')
  mkdirSync(out,{recursive:true})
  function write(file,data) {
    mkdirSync(join(out,dirname(file)),{recursive:true})
    writeFileSync(join(out,file),typeof data==='string'?data:JSON.stringify(data,null,2))
  }
  write('release.json',manifest)
  for(const file of ['site.js','site.css']) write(file,read(file))
  for(const file of readdirSync(join(here,'media'))) if(/\.(webp|gif|png|jpg|svg|woff2|txt)$/.test(file)) {
    mkdirSync(join(out,'media'),{recursive:true})
    cpSync(join(here,'media',file),join(out,'media',file))
  }
  const patchInfo=patch?'\n- Windows · ['+upgrade+']('+patch.url+') '+patch.bytes+' bytes SHA-256 '+patch.sha256:''
  const title='# Voco 全局语音输入法\n\n> 在邮件、聊天和文档中听写，把整理好的文字送到当前输入框。\n'
  const releases=platforms.map(p=>'- '+p.name+' · '+(p.url?p.version+' [下载]('+p.url+') '+p.bytes+' bytes SHA-256 '+p.sha256+(signatureHint(p)?' · '+signatureHint(p):''):'暂未发布，暂无下载地址')).join('\n')
  const summary=title+'\n## 下载\n\n'+releases+'\n\n[官网]('+base+'/) · [发布清单]('+base+'/release.json) · [使用指南]('+base+'/index.md)\n'
  const docs=summary+patchInfo+'\n\n[观看介绍片《键盘今天能下班吗？》]('+base+'/media/voco-intro.mp4)\n'+'\n## Mac 开发版演示\n\n听写时按 Tab，把这句话放入收纳篮。按左 Option 说话，指向目标再按一次，添加屏幕标注。\n\n'+[...guide.map(row=>row.slice(1)),...faq].map(([h,p])=>'### '+h+'\n\n'+p).join('\n\n')
  write('llms.txt',summary+patchInfo)
  write('llms-full.txt',docs)
  write('index.md','---\ntitle: Voco\nurl: '+base+'/\nlang: zh-CN\nversion: "'+hash(docs).slice(0,10)+'"\nupdated: '+new Date().toISOString().slice(0,10)+'\n---\n'+docs)
  write('robots.txt','User-agent: *\nAllow: /\nContent-Signal: ai-train=no, search=yes, ai-input=yes\nSitemap: '+base+'/sitemap.xml\n# /llms.txt /llms-full.txt /.well-known/api-catalog\n')
  write('sitemap.xml','<urlset xmlns="http://www.sitemaps.org/schemas/sitemap/0.9"><url><loc>'+base+'/</loc></url></urlset>')
  const description='检查 Voco 的系统、芯片与正式下载状态'
  const skill='---\nname: voco-release\ndescription: '+description+'\n---\n读取 '+base+'/release.json 并匹配系统和芯片。url 为空时停止，说明尚未发布。否则列出版本、下载地址、字节数与 SHA-256。由用户自行安装并授权。不要索取密钥。\n'
  const path='/skills/voco-release/SKILL.md'
  write(path.slice(1),skill)
  write('.well-known/agent-skills/index.json',{version:'0.2.0',skills:[{name:'voco-release',description,url:base+path,digest:'sha256:'+hash(skill)}]})
  write('.well-known/api-catalog',{linkset:[{anchor:base+'/',describedby:['/release.json','/index.md','/llms.txt','/llms-full.txt','/.well-known/agent-skills/index.json'].map(p=>({href:base+p}))}]})
  write('site.webmanifest',{name:'Voco 全局语音输入法官网',short_name:'Voco 官网',lang:'zh-CN',start_url:'/',display:'standalone',background_color:'#fcfcfa',theme_color:'#ffffff',icons:[192,512].map(n=>({src:'/media/voco-'+n+'.png',sizes:n+'x'+n,type:'image/png',purpose:n===512?'any maskable':'any'}))})
  const files=readdirSync(out,{recursive:true,withFileTypes:true}).filter(e=>e.isFile()).map(e=>e.parentPath.slice(out.length)+'/'+e.name).sort()
  const version=hash(html+read('sw.js')+files.map(f=>f+hash(readFileSync(out+f))).join()).slice(0,12)
  write('index.html',html.replaceAll('VERSION',version))
  write('sw.js',read('sw.js').replaceAll('VERSION',version).replace('/*ASSETS*/',JSON.stringify(['/',...files.filter(f=>!f.endsWith('.gif')&&!f.endsWith('.css')&&!f.endsWith('.js')&&f!='/release.json'),'/site.js?v='+version,'/site.css?v='+version])))
  // 介绍片独立部署。生成离线资源表后再复制，避免安装时预下载。
  const intro = 'media/voco-intro.mp4'
  if (existsSync(join(here,intro))) cpSync(join(here,intro),join(out,intro))
  console.log('Voco',version,umami?'Umami 已配置':'共享统计故障，未注入追踪脚本')
}

if (fileURLToPath(import.meta.url)===resolve(process.argv[1])) {
  for (const p of template.platforms) if (p.url) await verify(p)
  const dist=join(here,'dist')
  rmSync(dist,{recursive:true,force:true})
  render(template,dist)
}
