package moe.n4tsu.ash;
import java.io.DataOutputStream;
import java.io.IOException;
import java.util.concurrent.TimeUnit;

public class HelperReadyTest {
    static final long MAGIC=0x81cdef1234567891L;
    static Process child(String mode)throws IOException{
        String java=System.getProperty("java.home")+"/bin/java";
        return new ProcessBuilder(java,"-cp",System.getProperty("java.class.path"),HelperReadyTest.class.getName(),mode).start();
    }
    static void fail(String mode,long timeout)throws Exception{
        Process p=child(mode);
        try{
            try{HelperReady.await(p,timeout);throw new AssertionError("accepted "+mode);}
            catch(IOException expected){}
            if(!p.waitFor(5,TimeUnit.SECONDS))throw new AssertionError("not stopped "+mode);
        }finally{p.destroyForcibly();}
    }
    public static void main(String[] args)throws Exception{
        if(args.length>0){
            if(args[0].equals("exit"))return;
            if(args[0].equals("timeout")){Thread.sleep(60000);return;}
            DataOutputStream out=new DataOutputStream(System.out);
            if(args[0].equals("short")){out.writeInt(1);out.flush();return;}
            if(args[0].equals("delayed"))Thread.sleep(150);
            out.writeLong(Long.reverseBytes(args[0].equals("bad")?0:MAGIC));out.flush();out.close();
            Thread.sleep(60000);return;
        }
        for(String mode:new String[]{"ready","delayed"}){
            Process p=child(mode);
            try{if(HelperReady.await(p,5000)!=MAGIC||!p.isAlive())throw new AssertionError(mode);}
            finally{p.destroyForcibly();p.waitFor(5,TimeUnit.SECONDS);}
        }
        fail("exit",5000);fail("short",5000);fail("bad",5000);fail("timeout",200);
        System.out.println("HelperReady: immediate, delayed, EOF, short, invalid and timeout paths passed");
    }
}
