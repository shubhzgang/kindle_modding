project('kindle-calculator', 'cpp',
  version : '1.0.0',
  default_options : ['cpp_std=c++17'],
  meson_version : '>=1.1'
)

# Try gtk2 (Kindle SDK) first, fallback to gtk3 (host) for native testing
gtk_dep = dependency('gtk+-2.0', required : false)
if not gtk_dep.found()
  gtk_dep = dependency('gtk+-3.0')
endif

sources = files('src/main.cpp')

executable('kindle-calculator',
  sources,
  dependencies : [gtk_dep],
  cpp_args : '-static-libstdc++',
  link_args : '-static-libstdc++',
  install : true
)
