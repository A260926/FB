import java.nio.file.*;
import java.util.regex.*;
public final class ExampleOutputCheck {
 public static void main(String[] args)throws Exception{
  String s=Files.readString(Path.of(args[0]));if(s.isBlank()||!s.stripLeading().startsWith("{")||!s.contains("\"frames\""))throw new AssertionError("example JSON framing");
  Matcher m=Pattern.compile("\\\"offset\\\"\\s*:").matcher(s);int n=0;while(m.find())n++;if(n<3)throw new AssertionError("example must emit three current offsets");
 }
}
