package org.stormengine.port;
import java.nio.charset.StandardCharsets;
import java.nio.file.*;
import java.util.zip.*;
import java.io.*;
/** Host JVM check of the JNI bridge: UTF-16 paths, results, staged progress and cancellation. */
public final class NativeArchives {
 static {System.loadLibrary("storm_archive");}
 interface Progress {boolean onProgress(int stage,String path,long bytes,long total,long files);}
 static final class Result {final int status;final String error,document;private Result(int s,String e,String d){status=s;error=e;document=d;}
  static Result of(int status,String error,String document){return new Result(status,error,document);}
  public String toString(){return status+"|"+error+"|"+document;}}
 static native Result discover(String source,String scratch,String password,Object assets,long[] limits,Progress progress);
 static native Result extractRoot(String source,String scratch,String password,String id,String staging,long[] limits,Progress progress);
 static native Result removeTree(String path);
 static native String checkSave(String path);
 static native String unsafePath(String path);
 static native String unsafeName(String name);
 static native boolean carriedSaveName(String name);
 static native boolean reservedSaveName(String name);
 static native String foldedSaveName(String name);
 static final long[] LIMITS={64L<<30,4L<<30,400000,3600,32L<<30,3,100,1<<20,768L<<20};
 static void require(boolean ok,String what){if(!ok)throw new AssertionError(what);}
 static String field(String json,String name){int at=json.indexOf("\""+name+"\":\"")+name.length()+4;return json.substring(at,json.indexOf('"',at));}
 public static void main(String[] args)throws Exception {
  Path root=Files.createTempDirectory("storm-jni-🚢-");
  try {
   Path source=root.resolve("источник-🚢"),scratch=root.resolve("scratch"),out=root.resolve("output-🚢");
   Files.createDirectory(source);Files.createDirectory(scratch);Files.createDirectory(out);
   Path input=source.resolve("игра-🚢.zip");
   String name="RESOURCE/Корабль-🚢.txt";
   try(ZipOutputStream zip=new ZipOutputStream(Files.newOutputStream(input))){
    for(String file:new String[]{name,"PROGRAM/game.c","engine.ini"}){
     zip.putNextEntry(new ZipEntry("Корсары/"+file));zip.write(file.getBytes(StandardCharsets.UTF_8));zip.closeEntry();
    }
   }
   Result info=discover(source.toString(),scratch.toString(),null,null,new long[]{1,2,3},null);
   require(info.status==6,"Invalid limits are explicit: "+info);
   final boolean[] reading={false};
   info=discover(source.toString(),scratch.toString(),null,null,LIMITS,(stage,path,bytes,total,files)->{reading[0]|=stage==1;return false;});
   require(info.status==0,"discover: "+info.error);require(reading[0],"Reading stage reported");
   require(info.document.contains("\"root\":\"Корсары/\"")&&info.document.contains("игра-🚢.zip"),"Discovery UTF-16 round trip: "+info.document);
   require(info.document.contains("\"identified\":false")&&info.document.contains("\"patch_set\":null")&&info.document.contains("\"patch_sets\":null"),"No layer: nothing identified: "+info.document);
   try(var files=Files.list(scratch)){require(files.count()==0,"Scratch empty after a plain archive");}
   String id=field(info.document,"id");
   info=extractRoot(source.toString(),scratch.toString(),null,id,out.toString(),LIMITS,(stage,path,bytes,total,files)->files>=1);
   require(info.status==7,"Callback true cancels: "+info);
   try(var files=Files.walk(out)){files.sorted(java.util.Comparator.reverseOrder()).filter(p->!p.equals(out)).forEach(p->p.toFile().delete());}
   final boolean[] observed={false};
   info=extractRoot(source.toString(),scratch.toString(),null,id,out.toString(),LIMITS,(stage,path,bytes,total,files)->{if(stage==3&&path.equals(name))observed[0]=true;return false;});
   require(info.status==0&&info.document==null,"extractRoot: "+info);require(observed[0],"Callback Unicode");
   require(Files.readString(out.resolve(name)).equals(name),"Output Unicode path and bytes");
   // A ZIP without the UTF-8 flag, names in the DOS code page (as Windows writes them on a Russian system): the
   // reader writes the UTF-8 names, the ones Java lists.
   Path dos=root.resolve("dos"),dosScratch=root.resolve("dos-scratch"),dosOut=root.resolve("dos-out");
   Files.createDirectory(dos);Files.createDirectory(dosScratch);Files.createDirectory(dosOut);
   try(ZipOutputStream zip=new ZipOutputStream(Files.newOutputStream(dos.resolve("dos.zip")),java.nio.charset.Charset.forName("IBM866"))){
    for(String file:new String[]{"RESOURCE/tavern_ГПК.tga.tx","PROGRAM/game.c","engine.ini"}){
     zip.putNextEntry(new ZipEntry("Игра/"+file));zip.write(file.getBytes(StandardCharsets.UTF_8));zip.closeEntry();
    }
   }
   info=discover(dos.toString(),dosScratch.toString(),null,null,LIMITS,null);
   require(info.status==0&&info.document.contains("\"root\":\"Игра/\""),"DOS names discovered: "+info);
   info=extractRoot(dos.toString(),dosScratch.toString(),null,field(info.document,"id"),dosOut.toString(),LIMITS,null);
   require(info.status==0,"DOS names extracted: "+info.error);
   require(java.util.Arrays.asList(dosOut.resolve("RESOURCE").toFile().list()).equals(java.util.Arrays.asList("tavern_ГПК.tga.tx")),"DOS name as UTF-8");
   // removeTree: a tree with names that are not UTF-8 (made by sh: a Java string cannot spell them).
   Path raw=root.resolve("raw");
   require(new ProcessBuilder("sh","-c","d=\"$0/$(printf 'a\\203b')\" && mkdir -p \"$d/c\" && : > \"$d/c/$(printf '\\377')\"",raw.toString()).inheritIO().start().waitFor()==0,"raw tree made");
   Result removed=removeTree(raw.toString());
   require(removed.status==0&&removed.document==null&&!Files.exists(raw),"removeTree: "+removed);
   // checkSave: the engine's save reader over a UTF-16 path; a file that is not a save is refused with the field.
   Path notSave=root.resolve("сохранение-🚢");Files.write(notSave,new byte[64]);
   String why=checkSave(notSave.toString());
   require(why!=null&&why.contains("packedSize 0")&&Files.size(notSave)==64,"checkSave: "+why);
   require(checkSave(root.resolve("нет").toString())!=null,"checkSave of a missing file");
   // The engine's rules for names in a save folder, as the app's export and restore ask them.
   require(carriedSaveName("Сохранение 1")&&carriedSaveName("я".repeat(127)),"a plain save name is carried");
   for(String bad:new String[]{"",".hidden","a/b","a\\b","a\0b","save.storm-tmp","save.storm-bak","save.storm-deleted","я".repeat(128)})
    require(!carriedSaveName(bad),"carried: "+bad);
   require(reservedSaveName("save.storm-deleted")&&!reservedSaveName("save")&&!reservedSaveName(".hidden"),"reserved names");
   require(foldedSaveName("Player-Игрок").equals("player-Игрок"),"folding is ASCII only: "+foldedSaveName("Player-Игрок"));
   // The one rule for untrusted names (safe_names.hpp), as the app asks it.
   require(unsafeName("Игра-🚢.zip")==null&&unsafeName("я".repeat(127))==null,"safe names: "+unsafeName("я".repeat(127)));
   for(String bad:new String[]{"","." ,"..","a/b","a\\b","C:x","x.","x ","a\u0085b","a\u0001b","я".repeat(128)})
    require(unsafeName(bad)!=null,"unsafe name accepted: "+bad);
   require(unsafePath("Корсары/RESOURCE/x.zip")==null,"a safe path");
   for(String bad:new String[]{"/abs.zip","dir/","a//b.zip","../x.zip","a/C:x.zip","a/".repeat(32)+"b"})
    require(unsafePath(bad)!=null,"unsafe path accepted: "+bad);
   System.out.println("JNI Unicode paths, discovery, staged progress, cancellation, root extraction, DOS names, tree removal and the save check and the name rule passed");
  } finally {
   try(var files=Files.walk(root)){files.sorted(java.util.Comparator.reverseOrder()).forEach(p->{try{Files.delete(p);}catch(IOException e){throw new RuntimeException(e);}});}
  }
 }
}
