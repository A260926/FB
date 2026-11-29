pub struct Checks { pub count:usize }
impl Checks { pub fn check(&mut self,condition:bool,message:&str){self.count+=1;assert!(condition,"{}",message);} }
pub struct TaskCase { pub group:&'static str,pub name:&'static str,pub run:fn(&mut Checks) }
