cd /tmp/k/w/c9
python3 ../c7/reg.py Regulator_Switching Regulator_Controller > ../c10/reg.log 2>&1
python3 ../c7/sen.py Sensor_Current Amplifier_Current Sensor_Energy Power_Management > ../c10/sen.log 2>&1
python3 ../c8/motor.py Driver_Motor > ../c10/motor.log 2>&1
python3 loadsw.py Power_Management Power_Protection Amplifier_Audio Driver_Motor Regulator_Linear Driver_LED Battery_Management Driver Amplifier_Operational Comparator Timer > ../c10/ls.log 2>&1
python3 vsbus.py Regulator_Controller Regulator_Switching Power_Management Driver_FET Battery_Management Driver_Motor > ../c10/vs.log 2>&1
python3 dio.py > ../c10/dio.log 2>&1
echo done >> ../c10/dio.log
