import java.lang.classfile.*; import java.lang.classfile.instruction.*; import java.lang.constant.*; import java.nio.file.*;
public class P { public static void main(String[] a) throws Exception {
 String n="app/freerouting/board/trace/PolylineTrace.class"; byte[] b=Files.readAllBytes(Path.of("/tmp/frk/jar/"+n)); var cf=ClassFile.of(); var m=cf.parse(b);
 byte[] o=cf.transformClass(m, ClassTransform.transformingMethodBodies(x->x.methodName().stringValue().equals("<init>"), (c,e)->{ 
   if(e instanceof ReturnInstruction){ c.aload(0); c.invokestatic(ClassDesc.of("app.freerouting.H"),"t",MethodTypeDesc.ofDescriptor("(Lapp/freerouting/board/trace/PolylineTrace;)V"));} c.with(e);} ));
 var p=Path.of("/tmp/patch/"+n); Files.createDirectories(p.getParent()); Files.write(p,o); } }
