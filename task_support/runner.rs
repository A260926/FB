mod check;
#[path="../checks/fetch_target.rs"] mod target;
fn main(){
 let mut names=std::collections::HashSet::new();
 for group in ["visibility","commit","samples"] {
  let cases:Vec<_>=target::CASES.iter().filter(|c|c.group==group).collect();
  assert!(cases.len()>=2,"need two cases in {group}");
  for case in cases {assert!(names.insert(case.name),"duplicate case");let mut c=check::Checks{count:0};(case.run)(&mut c);assert!(c.count>=4,"empty/short case {}",case.name);}
 }
 assert_eq!(names.len(),target::CASES.len(),"unexpected group");
 println!("TARGET_OK cases={}",names.len());
}
