package android.util;
import java.io.*;
import java.nio.file.*;
/** Test double, not Android's AtomicFile. Injects write-start failures. */
public final class AtomicFile {
    public static String failWriteFor=null;
    private final File file,temp;
    public AtomicFile(File base){file=base;temp=new File(base.getPath()+".new");}
    public File getBaseFile(){return file;}
    public FileInputStream openRead()throws FileNotFoundException{return new FileInputStream(file);}
    public FileOutputStream startWrite()throws IOException{
        if(file.getName().equals(failWriteFor)){failWriteFor=null;throw new IOException("injected");}
        return new FileOutputStream(temp);
    }
    public void finishWrite(FileOutputStream out){
        try{out.close();Files.move(temp.toPath(),file.toPath(),StandardCopyOption.REPLACE_EXISTING,StandardCopyOption.ATOMIC_MOVE);}
        catch(IOException e){throw new RuntimeException(e);}
    }
    public void failWrite(FileOutputStream out){try{out.close();Files.deleteIfExists(temp.toPath());}catch(IOException ignored){}}
}
