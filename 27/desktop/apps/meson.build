project('vana-apps', 'c', version : '27.0.6', default_options : ['c_std=gnu11', 'warning_level=2', 'buildtype=release'])
add_project_arguments('-Wno-unused-parameter', '-Wno-format-truncation', '-Wno-missing-field-initializers', language : 'c')
cc = meson.get_compiler('c')

# Wayland protocol code
scanner = find_program(dependency('wayland-scanner', native : true).get_variable('wayland_scanner'))
wp = dependency('wayland-protocols').get_variable('pkgdatadir')
protos = []
foreach x : [wp / 'stable/xdg-shell/xdg-shell.xml', wp / 'unstable/xdg-decoration/xdg-decoration-unstable-v1.xml']
  base = x.split('/')[-1].replace('.xml', '')
  protos += custom_target(base + '-h', input : x, output : base + '-client-protocol.h',
                          command : [scanner, 'client-header', '@INPUT@', '@OUTPUT@'])
  protos += custom_target(base + '-c', input : x, output : base + '-protocol.c',
                          command : [scanner, 'private-code', '@INPUT@', '@OUTPUT@'])
endforeach

ui = static_library('vanaui', 'vanaui.c', '../vanawm/icons.c', '../vanawm/logo.c', '../vanawm/theme.c', protos,
  dependencies : [dependency('wayland-client'), dependency('xkbcommon'), dependency('pangocairo'), dependency('cairo'),
                  cc.find_library('m')])
uidep = declare_dependency(link_with : ui, sources : protos,
  dependencies : [dependency('wayland-client'), dependency('xkbcommon'), dependency('pangocairo'), cc.find_library('m')])

executable('vana-files', 'files.c', dependencies : [uidep, dependency('gdk-pixbuf-2.0')], install : true)
install_data('vana-files.desktop', install_dir : get_option('datadir') / 'applications')
executable('vana-settings', 'settings.c', dependencies : uidep, install : true)
install_data('vana-settings.desktop', install_dir : get_option('datadir') / 'applications')
executable('vana-installer', 'installer.c', dependencies : uidep, install : true)
install_data('vana-installer.desktop', install_dir : get_option('datadir') / 'applications')
executable('vana-notepad', 'notepad.c', dependencies : uidep, install : true)
install_data('notepad.desktop', install_dir : get_option('datadir') / 'applications')
install_data('vana-install', install_dir : get_option('bindir'), install_mode : 'rwxr-xr-x')
executable('vana-monitor', 'monitor.c', dependencies : uidep, install : true)
install_data('vana-monitor.desktop', install_dir : get_option('datadir') / 'applications')
executable('vana-music', 'music.c', dependencies : [uidep, dependency('gstreamer-1.0')], install : true)
install_data('vana-music.desktop', install_dir : get_option('datadir') / 'applications')
executable('vana-software', 'software.c', dependencies : uidep, install : true)
install_data('vana-software.desktop', install_dir : get_option('datadir') / 'applications')
executable('vana-welcome', 'welcome.c', dependencies : uidep, install : true)
install_data('vana-welcome.desktop', install_dir : get_option('datadir') / 'applications')
