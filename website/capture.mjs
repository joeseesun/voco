// [INPUT]: 接收 Blood 导出的双倍分辨率设置页和教程帧目录。
// [OUTPUT]: 生成两端 WebP、Mac 教程 GIF 和首选静帧。
// [POS]: 本机维护素材时使用。生产构建不运行编码器。
// [PROTOCOL]: Update this header on change, then check AGENTS.md
import {execFileSync as run} from 'node:child_process'
import {mkdtempSync, rmSync} from 'node:fs'
import {join} from 'node:path'
import {fileURLToPath} from 'node:url'
import {tmpdir} from 'node:os'
import assert from 'node:assert/strict'

const [shots, frames] = process.argv.slice(2)
assert(shots && frames,'node capture.mjs <设置截图目录> <教程帧目录>')
const media = fileURLToPath(new URL('./media/',import.meta.url))
const tmp = mkdtempSync(join(tmpdir(),'voco-gif-'))
const screens = {
  dictate:0, recording:'format', sounds:2, voice:3, dictionary:4, terms:8, learn:'suggest',
  context:'consent', rules:'edit', translate:9, tts:16, phrases:15, format:12,
  annotation:1, basket:14, history:10, export:'export', privacy:'private', backup:'backup',
  connection:'api', agent:6, basic:11
}
// 完整教程的组号、片段号与代表帧。每两帧采样一次。
const clips = {
  tap:[2,1], mouse:[1,1], sound:[11,1], rewrite:[0,1], translate:[5,0],
  selection:[5,3], tidy:[6,4], phrase:[6,0], dictionary:[6,2], terms:[8,4],
  annotate:[3,0], edit:[3,1], collect:[1,3], batch:[1,4], read:[7,0],
  paste:[5,4], offline:[8,0], appearance:[11,4], tools:[9,3]
}
// 设置步骤只截内容栏，保留控件和说明。坐标为双倍像素。
const steps = {
  recording:[212,5,'polish','format'],
  learn:[120,8,'review','suggest'],
  context:[120,8,'more','consent'],
  rules:[124,'list','edit','verbatim'],
  scope:[490,1,'window','region','screen'],
  export:[124,10,'choose','export'],
  backup:[102,13,'keep','backup'],
  agent:[120,'api','tools','off',6],
  privacy:[102,13,'private']
}
const shot = (os,id)=>join(shots,os+'-'+id+'.png')
function encode(name,pattern,fps,filter,still) {
  const base = join(media,'demo-'+name)
  const source = join(tmp,'out.gif')
  const palette = 'split[a][b];[a]palettegen=max_colors=128[p];[b][p]paletteuse=dither=none:diff_mode=rectangle'
  run('ffmpeg',['-loglevel','error','-y','-framerate',fps,'-i',pattern,'-vf',filter+palette,'-loop','0',source])
  run('gifsicle',['-O3','--no-comments',source,'-o',base+'.gif'])
  run('cwebp',['-quiet','-q','88',still,'-o',base+'.webp'])
}
try {
  for (const [key,id] of Object.entries(screens)) {
    for (const os of ['mac','windows']) {
      run('cwebp',['-quiet','-q','90','-m','6','-sharp_yuv',shot(os,id),'-o',join(media,os==='mac'?key+'.webp':'win-'+key+'.webp')])
    }
  }
  for (const [name,[group,clip]] of Object.entries(clips)) {
    const path = join(frames,group+'-'+clip+'-')
    encode(name,path+'%d.png','10','',path+'45.png')
  }
  for (const [name,[y,...ids]] of Object.entries(steps)) {
    const set = mkdtempSync(join(tmp,'steps-'))
    for (const [index,id] of ids.entries()) {
      run('ffmpeg',['-loglevel','error','-i',shot('mac',id),'-vf','crop=1136:710:360:'+y+',scale=992:620:flags=lanczos','-frames:v','1',join(set,index+'.png')])
    }
    encode(name,join(set,'%d.png'),'1/2','',join(set,(ids.length-1)+'.png'))
  }
} finally {
  rmSync(tmp,{recursive:true,force:true})
}
