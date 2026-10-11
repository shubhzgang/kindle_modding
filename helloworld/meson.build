project('kindle-helloworld', 'c',
  version : '1.0.0',
  default_options : ['c_std=c11', 'warning_level=2'],
  meson_version : '>=1.1'
)

# For KUAL/MRPI you typically install to /mnt/us, but for now just build executable
executable('kindle-helloworld',
  'src/main.c',
  install : true
)
