model Rail "A rail // not a comment"
  parameter Real tau(unit="s") = 5e-4;
  Real v5(unit="V", start=0, fixed=true);
equation
  /* print is only a word here */
  der(v5) = (5 - v5) / tau;
end Rail;
