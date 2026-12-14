project('vanawm', 'c', version : '27.0.7', default_options : ['c_std=gnu11', 'warning_level=2', 'buildtype=release'])
add_project_arguments('-DWLR_USE_UNSTABLE', '-Wno-unused-parameter', '-Wno-format-truncation', language : 'c')
cc = meson.get_compiler('c')
m = cc.find_library('m')
pangocairo = dependency('pangocairo')
systemd = dependency('libsystemd')

# the desktop: window manager, taskbar, start menu, quick settings, notifications, lock screen
executable('vanawm', 'main.c', 'draw.c', 'logo.c', 'icons.c', 'shell.c', 'theme.c', 'desk.c',
  dependencies : [dependency('wlroots-0.20'), dependency('wayland-server'), dependency('xkbcommon'),
                  dependency('libinput'), dependency('libdrm'), pangocairo, dependency('cairo'),
                  dependency('alsa'), dependency('gdk-pixbuf-2.0'), systemd, m],
  install : true)
# boot animation
executable('vana-splash', 'vana-splash.c', 'logo.c', 'theme.c', dependencies : [pangocairo, dependency('libdrm'), m], install : true)
# lock screen password check (setuid root: reads /etc/shadow, checks only the caller's own account)
executable('vana-checkpass', 'vana-checkpass.c', dependencies : cc.find_library('crypt'), install : true,
  install_mode : ['rwsr-xr-x', 'root', 'root'])
# login manager on tty1: login screen (vanawm --greeter) → desktop session of that user
executable('vana-login', 'vana-login.c', install : true, install_dir : get_option('sbindir'))
install_data('vana-login.service', install_dir : 'lib' / 'systemd' / 'system')
# screenshots (wlr-screencopy)
scanner = find_program(dependency('wayland-scanner', native : true).get_variable('wayland_scanner'))
sc_xml = 'protocol/wlr-screencopy-unstable-v1.xml'
sc_h = custom_target('sc-h', input : sc_xml, output : 'wlr-screencopy-unstable-v1-client-protocol.h',
                     command : [scanner, 'client-header', '@INPUT@', '@OUTPUT@'])
sc_c = custom_target('sc-c', input : sc_xml, output : 'wlr-screencopy-unstable-v1-protocol.c',
                     command : [scanner, 'private-code', '@INPUT@', '@OUTPUT@'])
executable('vana-shot', 'vana-shot.c', sc_h, sc_c, dependencies : [dependency('wayland-client'), dependency('cairo')],
           install : true)
# send a notification from scripts
executable('vana-notify', 'vana-notify.c', dependencies : systemd, install : true)

install_data('openvana27-session', install_dir : get_option('bindir'), install_mode : 'rwxr-xr-x')
install_data('foot.ini', install_dir : get_option('sysconfdir') / 'xdg' / 'openvana' / 'foot')
install_data('openvana27-desktop.sh', install_dir : get_option('sysconfdir') / 'profile.d')
install_data('sounds/startup.wav', 'sounds/notify.wav', install_dir : get_option('datadir') / 'sounds' / 'openvana')
install_data('vana-splash.service', install_dir : 'lib' / 'systemd' / 'system')
install_data('getty-tty1/vana-splash.conf', install_dir : 'lib' / 'systemd' / 'system' / 'getty@tty1.service.d')
