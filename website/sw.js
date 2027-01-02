// [INPUT]: 构建注入站点版本和离线资源。
// [OUTPUT]: 网络优先，按需缓存功能动图，断网回退同名静帧。
// [POS]: 不缓存安装包和实时发布清单。
// [PROTOCOL]: Update this header on change, then check AGENTS.md
const cacheName = 'voco-VERSION'
const files = /*ASSETS*/
self.addEventListener('install',e=>e.waitUntil((async()=>{
  const cache=await caches.open(cacheName)
  await cache.addAll(files)
  await self.skipWaiting()
})()))
self.addEventListener('activate',e=>e.waitUntil((async()=>{
  for(const name of await caches.keys()) if(name.startsWith('voco-') && name!==cacheName) await caches.delete(name)
  await self.clients.claim()
})()))
self.addEventListener('fetch',e=>{
  const url=new URL(e.request.url)
  if(url.origin!==location.origin || e.request.method!=='GET') return
  const path=url.pathname==='/'?'/':url.pathname+url.search
  const gif=path.match(/^\/media\/(shelf|mark|demo-[a-z]+)\.gif$/)
  if(!files.includes(path) && !gif) return
  e.respondWith((async()=>{
    const cache=await caches.open(cacheName)
    try {
      const response=await fetch(e.request)
      if(response.ok && gif) await cache.put(path,response.clone())
      return response
    } catch {
      return await cache.match(path) || (gif && await cache.match(path.replace('.gif','.webp'))) || Response.error()
    }
  })())
})
