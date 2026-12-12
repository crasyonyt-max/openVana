project('vana-browser', 'c', version : '27.0.1', default_options : ['c_std=gnu11', 'warning_level=2', 'buildtype=release'])
add_project_arguments('-Wno-unused-parameter', '-Wno-missing-field-initializers', language : 'c')
executable('vana-browser', 'browser.c', dependencies : [dependency('gtk4'), dependency('webkitgtk-6.0')], install : true)
install_data('vana-browser.desktop', install_dir : get_option('datadir') / 'applications')
