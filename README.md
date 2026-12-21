# Pear

Music app for the Innioasis Y1 (Nugget OS), built on `liby1`.

## Requirements
- `arm-linux-gnueabihf-gcc` cross toolchain
- [Nugget](https://github.com/) checkout providing `liby1` and `video` (default `../!nugget/main`)
- Static ARM FFmpeg in `third_party/ffmpeg_arm_static` (`include/` + `lib/`); not tracked in git
- Python 3 + Pillow to regenerate bitmaps: `python tools/gen_pear_bitmaps.py`

## Build
```
make                                   # -> build/pear
make NUGGET_DIR=/path/to/nugget/main   # custom liby1/video location
make FFMPEG_DIR=/path/to/ffmpeg        # custom FFmpeg
make stage                             # copy into dist/
```
Override `VERSION`, `CROSS_COMPILE`, `STAGE_DIR` the same way. Header changes trigger rebuilds automatically.
