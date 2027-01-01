# [INPUT]: 使用 dmgbuild 传入的签名应用与双分辨率背景。
# [OUTPUT]: 使用 LZMA 压缩，指定 Finder 窗口和拖放位置。
# [POS]: 与 background.swift 共用 680 × 424 点画布。
# [PROTOCOL]: Update this header on change, then check AGENTS.md
format = 'ULMO'
compression_level = 9
files = [defines['app']]
symlinks = {'Applications': '/Applications'}
icon = defines['app'] + '/Contents/Resources/Voco.icns'
background = defines['art']
window_rect = ((280, 160), (680, 484))
icon_locations = {'Voco.app': (132, 223), 'Applications': (548, 223)}
icon_size = 112
text_size = 14
default_view = 'icon-view'
show_icon_preview = False
show_toolbar = show_status_bar = show_sidebar = show_pathbar = False
