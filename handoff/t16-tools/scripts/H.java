package app.freerouting;
public class H { public static void t(app.freerouting.board.trace.PolylineTrace t){ if(t.getHalfWidth()!=0) return;
 var n=t.getNetNumber(0); if(t.cornerCount()<1) return; StringBuilder s=new StringBuilder("ZERO net "+t.board.rules.nets.get(n).name+" layer "+t.getLayer()); 
 s.append(" "+t.firstCorner()+t.lastCorner()+t.cornerCount()); System.out.println(s); } }
