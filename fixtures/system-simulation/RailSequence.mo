model RailSequence "Start sequence and load step of two supply rails"
  // Synthetic and redistributable. No Modelica library, no annotation.
  // Each unit is a unit of the SI. A parameter without a unit has no dimension.
  parameter Real vIn(unit="V") = 24 "Input voltage";
  parameter Real iLoad5(unit="A") = 1 "Steady load of the 5 V rail";
  parameter Real iStep(unit="A") = 0 "Load of the 5 V rail that starts at tStep";
  parameter Real iLoad33(unit="A") = 0.5 "Steady load of the 3.3 V rail";
  parameter Real vGood(unit="V") = 4.5 "Threshold of the supervisor U2";
  parameter Real tDelay(unit="s") = 2e-3 "Delay of the supervisor U2";
  parameter Real tStep(unit="s") = 15e-3 "Time of the load step";
  parameter Real vSet5(unit="V") = 5 "Output of U1 without a load at 24 V";
  parameter Real kLine = 0.002 "Change of the 5 V rail for each volt of the input";
  parameter Real rOut5(unit="Ohm") = 0.05 "Steady output resistance of U1";
  parameter Real rStep5(unit="Ohm") = 0.1 "More output resistance of U1 for a fast change";
  parameter Real tLoop5(unit="s") = 2e-4 "Recovery time constant of U1";
  parameter Real tSoft5(unit="s") = 1e-3 "Soft start time of U1";
  parameter Real vSet33(unit="V") = 3.3 "Output of U3 without a load";
  parameter Real rOut33(unit="Ohm") = 0.1 "Output resistance of U3";
  parameter Real tSoft33(unit="s") = 5e-4 "Soft start time of U3";
  Real v5(unit="V") "Voltage of the net +5V";
  Real v33(unit="V") "Voltage of the net +3V3";
  Real iNow(unit="A") "Load current of the 5 V rail after the start";
  Real iSlow(unit="A", start=iLoad5, fixed=true) "Load current that the loop of U1 follows";
  Real ramp5 "Part of the 5 V soft start, from 0 to 1";
  Real ramp33 "Part of the 3.3 V soft start, from 0 to 1";
  Boolean good(start=false, fixed=true) "The 5 V rail is above the threshold of U2";
  discrete Real tEnable(unit="s", start=1, fixed=true) "Time at which U2 enables U3";
equation
  iNow = if time < tStep then iLoad5 else iLoad5 + iStep;
  der(iSlow) = (iNow - iSlow) / tLoop5;
  ramp5 = if time < tSoft5 then time / tSoft5 else 1;
  v5 = ramp5 * (vSet5 + kLine * (vIn - 24) - rOut5 * iNow - rStep5 * (iNow - iSlow));
  good = v5 > vGood;
  when good then
    tEnable = time + tDelay;
  end when;
  ramp33 = if not good or time < tEnable then 0 else if time < tEnable + tSoft33 then (time - tEnable) / tSoft33 else 1;
  v33 = ramp33 * (vSet33 - rOut33 * iLoad33);
end RailSequence;
