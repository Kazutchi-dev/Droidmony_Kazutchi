package moe.n4tsu.ash;

import java.io.DataInputStream;
import java.io.IOException;
import java.util.concurrent.ExecutionException;
import java.util.concurrent.FutureTask;
import java.util.concurrent.TimeUnit;
import java.util.concurrent.TimeoutException;

/** One-shot readiness notification from the new native helper process.
 * Only the boot thread waits; the temporary reader dies on EOF or cancellation.
 */
final class HelperReady {
    static long await(Process process,long timeoutMs) throws IOException,InterruptedException {
        FutureTask<Long> read=new FutureTask<>(()->{
            try(DataInputStream input=new DataInputStream(process.getInputStream())){
                long magic=Long.reverseBytes(input.readLong());
                if((magic&1L)==0)throw new IOException("invalid helper instance id");
                return magic;
            }
        });
        Thread reader=new Thread(read,"msh-ready");
        reader.setDaemon(true);
        reader.start();
        boolean success=false;
        try{
            long magic=read.get(timeoutMs,TimeUnit.MILLISECONDS);
            if(!process.isAlive())throw new IOException("helper exited after readiness");
            success=true;
            return magic;
        }catch(TimeoutException e){
            throw new IOException("helper readiness timeout",e);
        }catch(ExecutionException e){
            throw new IOException("helper readiness failed",e.getCause());
        }finally{
            if(!success){process.destroyForcibly();read.cancel(true);}
        }
    }
}
