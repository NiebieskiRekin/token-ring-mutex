project('token-ring-mutex', 'cpp',
  version : '0.1',
  default_options : ['warning_level=3', 'cpp_std=c++17', 'optimization=3']
)

executable('main',
           'src/main.cpp',
           link_args: ['-static-libstdc++'],
           install: true,
           install_dir: 'bin')