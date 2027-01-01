project(
    'big-eye',
    'c',
    version: '0.1.0',
    license: 'GPL-3.0-or-later',
    meson_version: '>=1.3.0',
    default_options: [
        'c_std=c23',
        'warning_level=3',
        'buildtype=release',
        'b_ndebug=if-release',
    ],
)

cc = meson.get_compiler('c')
libm = cc.find_library('m', required: false)

sdl3 = dependency('sdl3', version: '>=3.2.0')
threads = dependency('threads')
libpng = dependency('libpng')
libturbojpeg = dependency('libturbojpeg')
libjxl = dependency('libjxl')
libopenjp2 = dependency('libopenjp2')
libtiff = dependency('libtiff-4')
libwebp = dependency('libwebp')
libnsgif = dependency('libnsgif')
libavif = dependency('libavif')
librsvg = dependency('librsvg-2.0')
cairo = dependency('cairo')
libheif = dependency('libheif', required: false)
libavformat = dependency('libavformat', required: false)
libavcodec = dependency('libavcodec', required: false)
libavutil = dependency('libavutil', required: false)
libswscale = dependency('libswscale', required: false)

dependencies = [
    sdl3,
    threads,
    libpng,
    libturbojpeg,
    libjxl,
    libopenjp2,
    libtiff,
    libwebp,
    libnsgif,
    libavif,
    librsvg,
    cairo,
]
if libm.found()
    dependencies += libm
endif
c_args = []
if get_option('yazi').allowed()
    c_args += ['-DHAVE_YAZI']
endif
if libheif.found()
    dependencies += libheif
    c_args += ['-DHAVE_LIBHEIF']
elif libavformat.found() and libavcodec.found() and libavutil.found() and libswscale.found()
    dependencies += [libavformat, libavcodec, libavutil, libswscale]
    c_args += ['-DHAVE_LIBAV']
endif

sources = [
    'src/main.c',
    'src/bigeye_error.c',
    'src/file_data.c',
    'src/image.c',
    'src/navigator.c',
    'src/prefetch.c',
    'src/yazi.c',
    'src/decode/decode_png.c',
    'src/decode/decode_jpeg.c',
    'src/decode/decode_jxl.c',
    'src/decode/decode_jpeg_2000.c',
    'src/decode/decode_tiff.c',
    'src/decode/decode_webp.c',
    'src/decode/decode_gif.c',
    'src/decode/decode_bmp.c',
    'src/decode/decode_tga.c',
    'src/decode/decode_heif.c',
    'src/decode/decode_avif.c',
    'src/decode/decode_svg.c',
]

executable(
    'big-eye',
    sources,
    c_args: c_args,
    include_directories: include_directories('src'),
    dependencies: dependencies,
    install: true,
)

install_data(
    'LICENSE',
    install_dir: get_option('datadir') / 'licenses' / 'big-eye',
)

if get_option('desktop')
    install_data(
        'data/big-eye.desktop',
        install_dir: get_option('datadir') / 'applications',
    )
    install_data(
        'data/big-eye.svg',
        install_dir: get_option('datadir') / 'icons/hicolor/scalable/apps',
    )
    foreach size : ['64', '128', '256']
        install_data(
            'data/icon-@0@.png'.format(size),
            install_dir: get_option('datadir') / 'icons/hicolor' / '@0@x@0@'.format(size) / 'apps',
            rename: 'big-eye.png',
        )
    endforeach
endif
