// [INPUT]: 从 GitHub 读取正式附件，复用当前站点的已验清单。
// [OUTPUT]: 发布完整静态目录。失败时原站保持可用。
// [POS]: systemd 每五分钟运行一次，只写自己的状态目录。
// [PROTOCOL]: Update this header on change, then check AGENTS.md
import {chmodSync,existsSync,mkdtempSync,readFileSync,readlinkSync,renameSync,rmSync,symlinkSync,unlinkSync} from 'node:fs'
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

function publish(dir,manifest) {
  const next=mkdtempSync(join(dir,'site-'))
  const current=join(dir,'current')
  const previous=join(dir,'previous')
  const retired=existsSync(previous) && readlinkSync(previous)
  try {
    render(manifest,next)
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

export async function sync(dir,{load=listReleases,check,refresh=false}={}) {
  const file=join(dir,'current/release.json')
  const old=existsSync(file) ? JSON.parse(readFileSync(file,'utf8')) : null
  const releases=await load()
  const {manifest,errors}=await resolvePlatforms(template,releases,old,check)
  const changed=refresh || !isDeepStrictEqual(manifest,old)
  if (changed) publish(dir,manifest)
  console.log(changed?'已更新':'无变化',manifest.platforms.map(p=>p.id+'='+(p.version||'待发布')).join(' '))
  if (errors.length) throw new Error('部分附件校验失败，下次重试 '+errors.join(', '))
  return manifest
}

if (fileURLToPath(import.meta.url)===resolve(process.argv[1])) {
  await sync(process.env.STATE_DIRECTORY,{refresh:process.argv.includes('--refresh')})
}
