const data=await fetch("/api/project").then(r=>r.json());document.querySelector("#project").textContent=JSON.stringify(data,null,2);
