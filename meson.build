project(
    'big-eye',
    'c',
    version: '0.1.0',
    license: 'MIT',
    meson_version: '>=1.3.0',
    default_options: [
        'c_std=c23',
        'warning_level=3',
        'buildtype=release',
        'b_ndebug=if-release',
    ],
)

sdl3 = dependency('sdl3', version: '>=3.2.0')
libpng = dependency('libpng')
threads = dependency('threads')

executable(
    'big-eye',
    'src/main.c',
    'src/bigeye_error.c',
    'src/image.c',
    'src/navigator.c',
    'src/prefetch.c',
    dependencies: [sdl3, libpng, threads],
    install: true,
)
