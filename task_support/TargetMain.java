public final class TargetMain {
 public static void main(String[] args)throws Exception{
  TaskChecks.group("topology",SweptSectionTests::topology);
  TaskChecks.group("kinetic",SweptSectionTests::kinetic);
  TaskChecks.group("scene",SweptSectionTests::scene);
  System.out.println("TARGET_COMPLETE groups=3");
 }
}
