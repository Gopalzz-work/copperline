import com.sun.jdi.*; import com.sun.jdi.event.*; import com.sun.jdi.request.*; import java.util.*;
public class W { public static void main(String[] a) throws Exception {
 var c=Bootstrap.virtualMachineManager().attachingConnectors().stream().filter(x->x.name().equals("com.sun.jdi.SocketAttach")).findFirst().get();
 var m=c.defaultArguments(); m.get("hostname").setValue("127.0.0.1"); m.get("port").setValue("5055");
 var vm=c.attach(m); String cn="app.freerouting.board.model.items.Trace";
 var p=vm.eventRequestManager().createClassPrepareRequest(); p.addClassFilter(cn); p.enable(); int n=0; vm.resume();
 while(true){ var s=vm.eventQueue().remove(); for(var e:s){ 
  if(e instanceof ClassPrepareEvent q){ for(var x:q.referenceType().methodsByName("<init>")){ vm.eventRequestManager().createBreakpointRequest(x.location()).enable(); } }
  else if(e instanceof BreakpointEvent b){ var f=b.thread().frame(0); var v=f.getArgumentValues(); 
   if(v.toString().contains("SKIP")) continue; int hw=-1; 
   for(int i=0;i<v.size();i++) if(v.get(i) instanceof IntegerValue iv && i<2 && iv.value()==0 && i==Integer.parseInt(a[0])) hw=0;
   if(hw==0){ System.out.println("ARGS "+v); for(var g:b.thread().frames()){ System.out.println("  "+g.location()+" "+g.location().method().name()); 
     try{ for(var lv:g.visibleVariables()){ var o=g.getValue(lv); if(o instanceof PrimitiveValue||o instanceof StringReference) System.out.println("      "+lv.name()+"="+o); else if(o instanceof ArrayReference ar && ar.length()<6) System.out.println("      "+lv.name()+"="+ar.getValues()); } }catch(Exception x){} if(g.location().method().name().equals("run")) break; }
     if(++n>=2){ vm.exit(1); return; } } }
  else if(e instanceof VMDisconnectEvent) return; } s.resume(); } } }
