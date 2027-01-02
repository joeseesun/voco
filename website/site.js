// [INPUT]: 使用构建生成的演示、截图和版本描述。
// [OUTPUT]: 按需加载介绍片，提供示例切换、播放、放大、复制和只读查询。
// [POS]: 在静态文稿上增强交互，不读取麦克风。
// [PROTOCOL]: Update this header on change, then check AGENTS.md
const one = selector => document.querySelector(selector)
const all = selector => document.querySelectorAll(selector)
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
  dialog.showModal()
}
one('#dismiss').onclick = () => dialog.close()
dialog.onclick = e => { if (e.target === dialog) dialog.close() }
dialog.onclose = () => { if (!dialog.open) full.removeAttribute('src') }
for (const qr of all('[data-qr]')) {
  qr.onclick = () => show(qr.title, '/media/'+qr.dataset.qr, qr.dataset.qr === 'reward.png' ? '感谢你支持 Voco' : '微信公众号「向阳乔木推荐看」')
}
const demos = []
for (const figure of all('figure')) {
  const img = figure.querySelector('img')
  const button = figure.querySelector('[data-toggle]')
  let play = !reduce.matches
  let visible = false
  let paused = null
  const poster = img.getAttribute('src')
  const gif = poster.replace('.webp','.gif')
  function refresh() {
    const active = visible && play && !dialog.open && !cinema.open && !document.hidden
    const src = active ? gif : paused || poster
    if (img.getAttribute('src') !== src) img.src = src
    button.textContent = play ? 'Ⅱ　暂停动图' : '▷　播放动图'
  }
  demos.push(refresh)
  new IntersectionObserver(([entry]) => {
    visible = entry.isIntersecting
    refresh()
  }).observe(figure)
  button.onclick = () => {
    paused = null
    if (play && img.complete && img.naturalWidth) {
      const frame = document.createElement('canvas')
      frame.width = img.naturalWidth
      frame.height = img.naturalHeight
      frame.getContext('2d').drawImage(img, 0, 0)
      paused = frame.toDataURL()
    }
    play = !play
    refresh()
  }
  for (const view of figure.querySelectorAll('[data-view]')) {
    view.onclick = () => {
      show(img.alt,play ? gif : paused || poster)
      demos.forEach(fn=>fn())
    }
  }
  reduce.addEventListener('change', () => { paused = null; play = !reduce.matches; refresh() })
}
for (const event of ['visibilitychange','close']) {
  document.addEventListener(event, () => demos.forEach(fn=>fn()), true)
}
const shot = one('.shot img')
one('.shot').onclick = () => show(shot.alt, shot.src)
for (const choice of all('.choices button')) {
  choice.onclick = () => {
    for (const item of all('.choices button')) {
      item.setAttribute('aria-expanded', String(item === choice))
      item.nextElementSibling.hidden = item !== choice
    }
    shot.alt = choice.textContent
    shot.src = '/media/'+choice.dataset.src+'.webp'
    if (matchMedia('(max-width:760px)').matches) one('.shot').scrollIntoView({block:'nearest'})
  }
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
