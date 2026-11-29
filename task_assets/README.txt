Normal synthetic assets, generated locally from constant color sources.
Both files: 32x32 YUV420p, 10fps, four frames, no audio, AVC Baseline level1.0.
Creator used FFmpeg/libx264; encoding is NOT required at runtime. Complete FLV files are supplied.
red.flv source: color=c=red:s=32x32:r=10:d=0.4
  x264 options: sps-id=0:keyint=10:min-keyint=10:scenecut=0:ref=1:qp=22:threads=1
blue.flv source: color=c=blue:s=32x32:r=10:d=0.4
  x264 options: sps-id=0:keyint=10:min-keyint=10:scenecut=0:ref=2:qp=30:threads=1
Other encoder options: -profile:v baseline -level 1.0 -pix_fmt yuv420p -an -fflags +bitexact -flags:v +bitexact -f flv
Asset copyright dedicated to CC0-1.0 by the creator.
