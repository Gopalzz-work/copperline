cd /tmp/w2; L="ecc83-pp ecc83-pp_v2 sonde_xilinx pic_programmer complex_hierarchy RoyalBlue54L-Feather StickHub interf_u multichannel_mixer CM5_MINIMA_3 One-Air-Max tinytapeout-demo kit-dev-coldfire-xilinx_5213"
for n in $L; do bash route.sh $n 60000; done > round6d.txt 2>&1
export D=s; for n in $L; do bash route.sh $n 60000; done > round6s.txt 2>&1
