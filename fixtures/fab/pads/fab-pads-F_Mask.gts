%TF.GenerationSoftware,KiCad,Pcbnew,10.0.9-10.0.9~ubuntu24.04.1*%
%TF.CreationDate,2026-12-23T10:02:24+00:00*%
%TF.ProjectId,fab-pads,6661622d-7061-4647-932e-6b696361645f,A*%
%TF.SameCoordinates,Original*%
%TF.FileFunction,Soldermask,Top*%
%TF.FilePolarity,Negative*%
%FSLAX46Y46*%
G04 Gerber Fmt 4.6, Leading zero omitted, Abs format (unit mm)*
G04 Created by KiCad (PCBNEW 10.0.9-10.0.9~ubuntu24.04.1) date 2026-12-23 10:02:24*
%MOMM*%
%LPD*%
G01*
G04 APERTURE LIST*
G04 Aperture macros list*
%AMRoundRect*
0 Rectangle with rounded corners*
0 $1 Rounding radius*
0 $2 $3 $4 $5 $6 $7 $8 $9 X,Y pos of 4 corners*
0 Add a 4 corners polygon primitive as box body*
4,1,4,$2,$3,$4,$5,$6,$7,$8,$9,$2,$3,0*
0 Add four circle primitives for the rounded corners*
1,1,$1+$1,$2,$3*
1,1,$1+$1,$4,$5*
1,1,$1+$1,$6,$7*
1,1,$1+$1,$8,$9*
0 Add four rect primitives between the rounded corners*
20,1,$1+$1,$2,$3,$4,$5,0*
20,1,$1+$1,$4,$5,$6,$7,0*
20,1,$1+$1,$6,$7,$8,$9,0*
20,1,$1+$1,$8,$9,$2,$3,0*%
%AMHorizOval*
0 Thick line with rounded ends*
0 $1 width*
0 $2 $3 position (X,Y) of the first rounded end (center of the circle)*
0 $4 $5 position (X,Y) of the second rounded end (center of the circle)*
0 Add line between two ends*
20,1,$1,$2,$3,$4,$5,0*
0 Add two circle primitives to create the rounded ends*
1,1,$1,$2,$3*
1,1,$1,$4,$5*%
%AMRotRect*
0 Rectangle, with rotation*
0 The origin of the aperture is its center*
0 $1 length*
0 $2 width*
0 $3 Rotation angle, in degrees counterclockwise*
0 Add horizontal line*
21,1,$1,$2,0,0,$3*%
%AMOutline4P*
0 Free polygon, 4 corners , with rotation*
0 The origin of the aperture is its center*
0 number of corners: always 4*
0 $1 to $8 corner X, Y*
0 $9 Rotation angle, in degrees counterclockwise*
0 create outline with 4 corners*
4,1,4,$1,$2,$3,$4,$5,$6,$7,$8,$1,$2,$9*%
%AMOutline5P*
0 Free polygon, 5 corners , with rotation*
0 The origin of the aperture is its center*
0 number of corners: always 5*
0 $1 to $10 corner X, Y*
0 $11 Rotation angle, in degrees counterclockwise*
0 create outline with 5 corners*
4,1,5,$1,$2,$3,$4,$5,$6,$7,$8,$9,$10,$1,$2,$11*%
%AMOutline6P*
0 Free polygon, 6 corners , with rotation*
0 The origin of the aperture is its center*
0 number of corners: always 6*
0 $1 to $12 corner X, Y*
0 $13 Rotation angle, in degrees counterclockwise*
0 create outline with 6 corners*
4,1,6,$1,$2,$3,$4,$5,$6,$7,$8,$9,$10,$11,$12,$1,$2,$13*%
%AMOutline7P*
0 Free polygon, 7 corners , with rotation*
0 The origin of the aperture is its center*
0 number of corners: always 7*
0 $1 to $14 corner X, Y*
0 $15 Rotation angle, in degrees counterclockwise*
0 create outline with 7 corners*
4,1,7,$1,$2,$3,$4,$5,$6,$7,$8,$9,$10,$11,$12,$13,$14,$1,$2,$15*%
%AMOutline8P*
0 Free polygon, 8 corners , with rotation*
0 The origin of the aperture is its center*
0 number of corners: always 8*
0 $1 to $16 corner X, Y*
0 $17 Rotation angle, in degrees counterclockwise*
0 create outline with 8 corners*
4,1,8,$1,$2,$3,$4,$5,$6,$7,$8,$9,$10,$11,$12,$13,$14,$15,$16,$1,$2,$17*%
%AMFreePoly0*
4,1,15,-1.000000,0.350000,-0.650000,0.700000,0.720000,0.700000,0.827151,0.678686,0.917990,0.617990,0.978686,0.527151,1.000000,0.420000,1.000000,-0.350000,0.650000,-0.700000,-0.720000,-0.700000,-0.827151,-0.678686,-0.917990,-0.617990,-0.978686,-0.527151,-1.000000,-0.420000,-1.000000,0.350000,-1.000000,0.350000,$1*%
%AMFreePoly1*
4,1,38,-0.832778,0.834094,-0.807909,0.818403,-0.112741,0.277716,-0.039158,0.297433,0.039158,0.297433,0.114805,0.277164,0.182628,0.238006,0.238006,0.182628,0.277164,0.114805,0.294528,0.050000,1.400000,0.050000,1.435355,0.035355,1.450000,0.000000,1.450000,-0.600000,1.435355,-0.635355,1.429062,-0.640687,0.729062,-1.140687,0.700000,-1.150000,0.000000,-1.150000,-0.035355,-1.135355,
-0.050000,-1.100000,-0.050000,-0.294527,-0.114805,-0.277164,-0.182628,-0.238006,-0.238006,-0.182628,-0.277164,-0.114805,-0.297433,-0.039158,-0.297433,0.039158,-0.296956,0.040936,-0.992091,0.581597,-1.013421,0.601838,-1.042352,0.652715,-1.049611,0.710789,-1.034094,0.767222,-0.998162,0.813421,-0.947285,0.842352,-0.889211,0.849611,-0.832778,0.834094,-0.832778,0.834094,$1*%
G04 Aperture macros list end*
%ADD10FreePoly0,30.000000*%
%ADD11Outline5P,-1.000000X0.700000X0.580000X0.700000X1.000000X0.280000X1.000000X-0.700000X-1.000000X-0.700000X0.000000*%
%ADD12Outline4P,-0.800000X-0.950000X0.800000X-0.450000X0.800000X0.450000X-0.800000X0.950000X45.000000*%
%ADD13Outline4P,-1.000000X-0.800000X1.000000X-0.800000X0.400000X0.800000X-0.400000X0.800000X0.000000*%
%ADD14FreePoly1,0.000000*%
%ADD15FreePoly1,90.000000*%
%ADD16HorizOval,1.000000X0.469846X0.171010X-0.469846X-0.171010X0*%
%ADD17RotRect,2.000000X1.000000X10.000000*%
%ADD18C,1.400000*%
%ADD19RoundRect,0.560000X-0.098756X-0.451051X0.341244X0.311051X0.098756X0.451051X-0.341244X-0.311051X0*%
%ADD20RoundRect,1.040000X-0.260000X-0.560000X0.260000X-0.560000X0.260000X0.560000X-0.260000X0.560000X0*%
%ADD21RoundRect,0.140000X0.560000X-0.860000X0.560000X0.860000X-0.560000X0.860000X-0.560000X-0.860000X0*%
%ADD22RoundRect,0.250000X-0.250000X-0.350000X0.250000X-0.350000X0.250000X0.350000X-0.250000X0.350000X0*%
G04 APERTURE END LIST*
D10*
%TO.C,U1*%
X4000000Y-4000000D03*
D11*
X8000000Y-4000000D03*
D12*
X12000000Y-4000000D03*
D13*
X16000000Y-4000000D03*
D14*
X4000000Y-8000000D03*
D15*
X8000000Y-8000000D03*
D16*
X12000000Y-8000000D03*
D17*
X16000000Y-8000000D03*
D18*
X4000000Y-12000000D03*
D19*
X8000000Y-12000000D03*
D20*
X12000000Y-12000000D03*
D21*
X16000000Y-12000000D03*
%TD*%
D22*
%TO.C,R1*%
X18200000Y-4000000D03*
X19800000Y-4000000D03*
%TD*%
%TO.C,R2*%
X18200000Y-10000000D03*
X19800000Y-10000000D03*
%TD*%
M02*
