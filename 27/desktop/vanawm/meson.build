project('vanawm', 'c', version : '27.0.1', default_options : ['c_std=c11', 'warning_level=2', 'buildtype=release'])
add_project_arguments('-DWLR_USE_UNSTABLE', '-Wno-unused-parameter', '-Wno-format-truncation', language : 'c')
cc = meson.get_compiler('c')
executable('vanawm', 'main.c', 'draw.c', 'icons.c',
  dependencies : [dependency('wlroots-0.20'), dependency('wayland-server'), dependency('xkbcommon'),
                  dependency('libinput'), dependency('libdrm'), dependency('pangocairo'), dependency('cairo'),
                  cc.find_library('m')],
  install : true)
install_data('openvana27-session', install_dir : get_option('bindir'), install_mode : 'rwxr-xr-x')
install_data('foot.ini', install_dir : get_option('sysconfdir') / 'xdg' / 'openvana' / 'foot')
install_data('openvana27-desktop.sh', install_dir : get_option('sysconfdir') / 'profile.d')
