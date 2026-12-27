project('tabletop', ['c','cpp'], version: '2.1.0', default_options: ['c_std=c17','cpp_std=c++17','warning_level=1'])
common = [dependency('json-glib-1.0'), dependency('pangocairo'), meson.get_compiler('c').find_library('m')]
board = static_library('table', ['src/table.c', 'src/engine.c', 'src/solitaire.c'], dependencies: common)
if get_option('gnome')
  executable('tabletop-ui', 'src/main.c', link_with: board,
             dependencies: common + [dependency('gtk4'),dependency('libadwaita-1')])
endif
if get_option('kde')
  executable('tabletop-kde', 'src/kde.cpp', link_with: board,
             dependencies: common + [dependency('qt6', modules: ['Widgets'])])
endif
solitaire_test = executable('solitaire-ui-test', ['tests/solitaire-test.c', 'src/solitaire.c'],
                            include_directories: include_directories('src'),
                            dependencies: meson.get_compiler('c').find_library('m'))
test('solitaire-ui', solitaire_test)
