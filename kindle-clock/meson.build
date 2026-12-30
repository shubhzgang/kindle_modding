project('kindle-clock', 'cpp',
  version : '1.0.0',
  default_options : ['cpp_std=c++17'],
  meson_version : '>=1.1'
)

# Try gtk2 (Kindle SDK) first, fallback to gtk3 (host) for native testing
gtk_dep = dependency('gtk+-2.0', required : false)
if not gtk_dep.found()
  gtk_dep = dependency('gtk+-3.0')
endif

executable('kindle-clock',
  'src/main.cpp',
  dependencies : [gtk_dep],
  # GTK2-era widgets are used on purpose: they exist in both GTK2 and GTK3
  cpp_args : '-Wno-deprecated-declarations',
  link_args : '-static-libstdc++',
  install : true
)
