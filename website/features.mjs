// [INPUT]: 对照 1.1.6 发布说明、应用教程和双平台设置。
// [OUTPUT]: 每条功能关联一段 Mac GIF 和一组设置图。网页与文字版共用此目录。
// [POS]: 功能按用途排列，下载状态与版本回退由 build.mjs 独立判断。
// [PROTOCOL]: Update this header on change, then check AGENTS.md
export const edition = '1.1.6'
export const groups = [
  ['input','语音输入','从第一句话开始',[
    ['tap','dictate','按一下说话，再按一下输入','Mac 按右 Option 开始听写，再按一次把文字送到光标处。也能按住说、松开结束，按 Esc 取消。'],
    ['recording','recording','边说边看，长句也能回看','录音条能跨屏拖动、途中换麦。字幕最多显示八行，上翻时录音继续。Mac 可单独开启 AI 实时润色，去停顿音、补标点。'],
    ['mouse','dictate','用鼠标说，点哪里就填哪里','开启长按左键、中键或侧键听写。选「点击粘贴」后，先说完，再点一下要填的输入框。'],
    ['sound','sounds','听提示音，确认录音状态','水泡、木琴等五种音色可调音量，开始、结束、取消都能单独试听。录音时可让电脑静音，Mac 还支持触控板振动。']
  ]],
  ['writing','写作翻译','选中一句，告诉它怎么改',[
    ['rewrite','translate','只改选中的文字','选中会议通知，说「客气一点」「缩成一句话」或「翻成英文」。Mac 用听写键，Windows 需开启改写快捷键。请先配置 AI 并关闭连续收纳。'],
    ['tidy','format','改口、重复、列点，自动整理','说「周四，不对，周五」就留下「周五」。本机能整理重复和列点。另开终稿 AI 排版后，长文可分段，改动正文时回退到本地稿。'],
    ['translate','translate','说中文，直接输入译文','配置文本服务后，Mac 按 Shift + 右 Option 开始，再按一次输入译文。可选 12 种目标语言，录音时切换只影响这一句。'],
    ['selection','translate','先看译文，再决定是否替换','开启选中翻译后，Mac 用 ⌥ T 预览，可朗读、复制或替换。Windows 在写作快捷键中开启选文翻译。']
  ]],
  ['lexicon','词典纠错','把常说的名字写对',[
    ['learn','learn','AI 学词，先看原句再添加','先检查最近输入的原文，确认发送后再分析。对照原句和次数勾选建议，批量加入词典。下次修改词典前可以撤销。'],
    ['context','context','同一个词，按语境决定怎么写','本机直接纠正常见拼写错误。单独开启 AI 语境判断后，模型可逐处选择是否替换歧义词。停录不等回复，来不及判断就保留原词。'],
    ['terms','terms','在原处改一次，下次就能用','在原输入框或标注中改正短词，也能从最近输入划词纠错。词对支持手动添加、批量粘贴、按来源筛选和暂停替换。'],
    ['dictionary','dictionary','不同项目，各用一本词典','固定 GitHub、iPhone 等英文拼写，按应用指定术语，拿最近原文试写。场景词典和纠错词对可分别导入、导出。']
  ]],
  ['markup','标注朗读','指给人看，也能读给你听',[
    ['annotate','annotation','指着海报说「改成晚上八点」','Mac 按左 Option 说出意见，指向时间再按一次。文字和箭头浮在屏幕上，原文件保持不变。'],
    ['edit','annotation','拖开文字，箭头留在原处','双击改字，回车保存。右键可换色、隐藏箭头、复制文字或移除。标注、清屏和截图都能单独换键或关闭。'],
    ['scope','annotation','一键复制带标注的截图','默认按箭头落点智能选取。也可指定标注所在窗口、标注区域或整个屏幕，复制后直接粘贴给同事或 AI。分享前请检查截图范围。'],
    ['read','tts','选中一段，听听读起来顺不顺','Mac 按 ⌥ R，Windows 按 Alt + R。没选文字时读最近终稿。可调语速、暂停或跳句，使用本机音色或自行启用云端朗读。']
  ]],
  ['notes','记录收纳','灵感先存，写完再发',[
    ['collect','basket','按 Tab，单独留住这一句','听写时按 Tab 暂存。开启连续收纳后，每句都进篮子。Mac 按 ⌥ B，Windows 按 Alt + B 开合浮窗，也可置顶或自动隐藏。'],
    ['batch','basket','拖一句，或一次拖走整篮','单击一条就复制，拖到输入框就填入。拖动「全部复制」按收纳顺序分段插入。主动收纳的内容单独保存在本机。'],
    ['paste','history','重贴上一句，找回识别原文','换个输入框，可直接重贴已有终稿。最近输入支持搜索、核对识别来源、复制原文、重新处理和失败重试。'],
    ['export','export','把几次口述导出成一份文档','筛选后多选，按列表顺序导出 Markdown 或 PDF，完成后可打开文件或所在文件夹。Windows 导出 PDF 需要 Microsoft Print to PDF。']
  ]],
  ['personal','应用规则','让每个应用各用一套习惯',[
    ['rules','rules','聊天、文档、代码，分别设置','从录音条切换场景，Voco 按应用记住选择。可指定词典、风格、转写和翻译模型，或开启「忠实原话」和按应用暂停听写。'],
    ['phrase','phrases','说一句短语，展开整段文字','把「我的地址」设为一段完整地址。下次单独说出这四个字就能填好，也适合常用回复和邮件落款。'],
    ['backup','backup','长听写意外中断，还能重试','最近输入默认退出即清除。开启本地保存后保留最近 50 条记录和待重试录音。再开长听写保护，每 30 秒更新一次本机录音。'],
    ['appearance','basic','换外观，随时暂停听写','切换浅色、深色和应用图标，设置开机启动与网络代理。关闭设置后仍可在菜单栏或托盘暂停输入和标注，随时恢复。']
  ]],
  ['local','模型隐私','选择哪些内容留在电脑上',[
    ['offline','voice','不连网，也能听写','打开「语音识别 ASR」选择本地或云端模型。Mac 首次下载 SenseVoice，准备期间可用 Apple 听写。Windows 自带 SenseVoice，可选 TinyASR、Whisper 或本机 Qwen3-ASR。'],
    ['privacy','privacy','一键切到「仅本机处理」','固定使用 SenseVoice，停用云端转写、在线文本处理、翻译、云端朗读和 CLI / MCP 访问。模型下载、更新检查和手动测试仍可联网。'],
    ['tools','connection','接入自己的模型和本机工具','连接 AI 服务，测试后再保存。也能用已登录的 Codex、Claude Code 等工具改写，设置并发上限。工具是否联网取决于各自配置。'],
    ['agent','agent','让 Agent 协助整理词典','1.1.6 新配置默认允许同一账户下的本机程序通过 CLI 和 MCP 查询听写原稿、终稿与词对，增删手动词对。可在「模型与连接」关闭访问，或用 mcp --read-only 限制单个连接。']
  ]]
]

export function catalog() {
  const index=groups.map(([id,label])=>`<a href="#${id}">${label}</a>`).join('')
  const sections=groups.map(([id,label,title,items],i)=>{
    const [first,,name]=items[0]
    const buttons=items.map(([gif,screen,text,desc],j)=>`<button id="${gif}" data-clip="${gif}" data-screen="${screen}" aria-pressed="${!j}" aria-controls="media-${id}"><strong>${text}</strong><span>${desc}</span></button>`).join('\n')
    return `<section class="topic" id="${id}" aria-labelledby="heading-${id}">
      <div class="chapter"><span>0${i+1}</span> ${label}</div>
      <h3 id="heading-${id}">${title}</h3>
      <div class="spread">
        <div class="topics">${buttons}</div>
        <figure id="media-${id}">
          <div class="modes" role="group" aria-label="${label}展示方式"><button data-mode="demo" aria-pressed="true">GIF 演示</button><button data-mode="mac" aria-pressed="false">Mac 截图</button><button data-mode="win" aria-pressed="false">Windows 布局</button></div>
          <button class="frame" data-view aria-label="放大 · ${name}"><img loading="lazy" decoding="async" width="992" height="620" src="/media/demo-${first}.webp" alt="${name}"></button>
          <figcaption><button data-toggle>播放动图</button><span class="source">Mac 示例</span><button data-view><svg><use href="#expand"/></svg>放大查看</button></figcaption>
        </figure>
      </div>
    </section>`
  }).join('\n')
  return `<div class="section-title"><h2>全部功能</h2><p>Voco ${edition} · ${groups.flatMap(g=>g[3]).length} 段操作演示</p></div>
    <p class="guide-note">点选功能看动图，切换到对应设置页看细节。示例来自 Mac 内置教程和设置步骤，Windows 布局由同版界面离屏生成。</p>
    <div class="index" role="navigation" aria-label="功能目录">${index}</div>${sections}`
}

export function manual(base) {
  return '## Voco '+edition+' 功能指南\n\n'+groups.map(([,label,,items])=>'### '+label+'\n\n'+items.map(([gif,screen,name,desc])=>
    `- **${name}**　${desc} [动图](${base}/media/demo-${gif}.gif) · [Mac](${base}/media/${screen}.webp) · [Windows 布局](${base}/media/win-${screen}.webp)`).join('\n')).join('\n\n')
}
