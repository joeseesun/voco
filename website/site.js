// [INPUT]: 使用构建生成的演示、截图和版本描述。
// [OUTPUT]: 按需加载介绍片，按视口播放分组动图，切换双平台截图、放大、复制和只读查询。
// [POS]: 在静态文稿上增强交互，不读取麦克风。
// [PROTOCOL]: Update this header on change, then check AGENTS.md
const one = selector => document.querySelector(selector)
const all = selector => document.querySelectorAll(selector)
document.documentElement.classList.add("js")
const menu = one('#menu')
function toggleMenu(open) {
  one('nav').classList.toggle('open', open)
  menu.setAttribute('aria-expanded', String(open))
}
menu.onclick = () => toggleMenu(menu.getAttribute('aria-expanded') !== 'true')
document.addEventListener('click', e => { if (!menu.contains(e.target)) toggleMenu(false) })
document.addEventListener('keydown', e => {
  if (e.key === 'Escape' && menu.getAttribute('aria-expanded') === 'true') {
    toggleMenu(false)
    menu.focus()
  }
})
const reduce = matchMedia('(prefers-reduced-motion: reduce)')
const examples = [
  [one('.heard p').textContent, one('#answer').textContent],
  ['第一点调整字号，第二点保留按钮', '1. 调整字号\n2. 保留按钮'],
  ['我想，我想，我想先看看', '我想先看看']
]
let current = 0
for (const button of all('[data-step]')) {
  button.onclick = () => {
    current = (current + Number(button.dataset.step) + examples.length) % examples.length
    const [raw, clean] = examples[current]
    one('.heard p').textContent = raw
    one('.switch span').textContent = '0' + (current+1) + ' / 03'
    const answer = one('#answer')
    answer.textContent = clean
    if (!reduce.matches) answer.animate([{opacity:0},{opacity:1}], {duration:400})
  }
}
const dialog = one('#lightbox')
const cinema = one('#cinema')
const intro = one('#intro')
const film = one('#cinema video')
const failure = one('#cinema p')
one('#cinema a').href = intro.href
intro.onclick = e => {
  if (!cinema.showModal || e.ctrlKey || e.metaKey || e.shiftKey || e.altKey) return
  e.preventDefault()
  failure.hidden = true
  cinema.showModal()
  demos.forEach(fn => fn())
  film.src = intro.href
  film.play().catch(error => {
    if (cinema.open && error.name === 'NotSupportedError') failure.hidden = false
  })
}
film.onerror = () => { if (cinema.open && film.hasAttribute('src')) failure.hidden = false }
one('#cinema button').onclick = () => cinema.close()
cinema.onclick = e => { if (e.target === cinema) cinema.close() }
cinema.onclose = () => {
  if (cinema.open) return
  film.pause()
  film.removeAttribute('src')
  film.load()
}
const full = one('#lightbox img')
function show(title, src, note = '') {
  one('#light-title').textContent = title
  one('#lightbox p').textContent = note
  one('#lightbox .viewer').classList.toggle('qr', Boolean(note))
  full.src = src
  full.alt = title
  dialog.classList.remove('original')
  zoom.hidden = Boolean(note)
  zoom.textContent = '查看原图'
  dialog.showModal()
  demos.forEach(fn => fn())
}
one('#dismiss').onclick = () => dialog.close()
dialog.onclick = e => { if (e.target === dialog) dialog.close() }
dialog.onclose = () => { if (!dialog.open) full.removeAttribute('src') }
for (const qr of all('[data-qr]')) {
  qr.onclick = () => show(qr.title, '/media/'+qr.dataset.qr, qr.dataset.qr === 'reward.png' ? '感谢你支持 Voco' : '微信公众号「向阳乔木推荐看」')
}
const demos = []
const zoom = one('#zoom')
zoom.onclick = () => {
  const actual = dialog.classList.toggle('original')
  zoom.textContent = actual ? '适应窗口' : '查看原图'
}
for (const figure of all('figure')) {
  const img = figure.querySelector('img')
  const button = figure.querySelector('[data-toggle]')
  const frame = figure.querySelector('.frame')
  const source = figure.querySelector('.source')
  const modes = figure.querySelectorAll('[data-mode]')
  const choices = figure.parentElement.querySelectorAll('[data-clip]')
  const recording = img.getAttribute('src')
  let choice = choices[0]
  let mode = 'demo'
  let play = !reduce.matches
  let visible = false
  function refresh() {
    const active = play && visible && !dialog.open && !cinema.open && !document.hidden
    const poster = choice ? '/media/demo-'+choice.dataset.clip+'.webp' : recording
    const src = mode === 'demo'
      ? active ? poster.replace('.webp','.gif') : poster
      : '/media/'+(mode === 'win' ? 'win-' : '')+choice.dataset.screen+'.webp'
    if (img.getAttribute('src') !== src) img.src = src
    button.hidden = mode !== 'demo'
    button.textContent = play ? 'Ⅱ　看静帧' : '▷　播放动图'
    if (choice) {
      source.textContent = {demo:'Mac 示例',mac:'Mac · 浅色',win:'Windows · 深色'}[mode]
      img.alt = choice.querySelector('strong').textContent + ' · ' + source.textContent
      frame.setAttribute('aria-label','放大 · '+img.alt)
      frame.classList.toggle('settings',mode !== 'demo')
    }
  }
  demos.push(refresh)
  new IntersectionObserver(([entry]) => {
    visible = entry.isIntersecting
    refresh()
  }).observe(figure)
  button.onclick = () => { play = !play; refresh() }
  for (const view of figure.querySelectorAll('[data-view]')) {
    view.onclick = () => show(img.alt,img.src)
  }
  for (const tab of modes) {
    tab.onclick = () => {
      mode = tab.dataset.mode
      for (const item of modes) item.setAttribute('aria-pressed',String(item === tab))
      refresh()
    }
  }
  for (const item of choices) {
    item.onclick = () => {
      choice = item
      for (const option of choices) option.setAttribute('aria-pressed',String(option === choice))
      refresh()
    }
  }
  reduce.addEventListener('change', () => { play = !reduce.matches; refresh() })
}
// 目录跟随当前章节。跳到单条功能时同时展示标题、说明和演示。
let sections
function followSection() {
  sections?.disconnect()
  const offset = Math.min(180, Math.floor(innerHeight/3))
  sections = new IntersectionObserver(entries => {
    const active = entries.find(entry => entry.isIntersecting)
    if (!active) return
    for (const link of all('.index a')) {
      if (link.hash === '#'+active.target.id) link.setAttribute('aria-current','location')
      else link.removeAttribute('aria-current')
    }
  }, {rootMargin:'-'+offset+'px 0px -'+(innerHeight-offset-1)+'px 0px'})
  for (const section of all('.topic')) sections.observe(section)
}
followSection()
window.addEventListener('resize',followSection)
function jumpToFeature() {
  const target = document.getElementById(location.hash.slice(1))
  if (!target?.matches('[data-clip]')) return
  target.click()
  target.closest('.topic').scrollIntoView({block:'start'})
}
window.addEventListener('hashchange',jumpToFeature)
for (const link of all('.highlights a')) link.onclick = () => {
  if (link.hash === location.hash) jumpToFeature()
}
jumpToFeature()
for (const event of ['visibilitychange','close']) {
  document.addEventListener(event, () => demos.forEach(fn=>fn()), true)
}
const copy = one('[data-copy]')
copy.onclick = async () => {
  const prompt = one('#prompt')
  try {
    await navigator.clipboard.writeText(prompt.textContent)
    copy.textContent = '已复制'
  } catch {
    window.getSelection().selectAllChildren(prompt)
    copy.textContent = '已选中，请手动复制'
  }
  setTimeout(() => copy.textContent = '复制提示词', 2600)
}
if (navigator.serviceWorker) navigator.serviceWorker.register('/sw.js')
if (navigator.modelContext?.registerTool) {
  for (const [name,description,url] of [
    ['get_release','查询 Voco 安装包发布状态','/release.json'],
    ['get_markdown_doc','阅读 Voco 官网说明','/index.md']
  ]) navigator.modelContext.registerTool({
    name, description, inputSchema:{type:'object', properties:{}},
    annotations:{readOnlyHint:true},
    execute:async () => ({content:[{type:'text',text:await (await fetch(url)).text()}]})
  })
}
