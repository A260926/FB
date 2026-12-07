// Drives the fixed production preview consumer (app/latest-preview.mjs via
// the runner-provided openPreview) through two editing sessions and reports
// exactly what was observed: every published view and how many resources
// were released. Each view carries the runner-stamped resource identity
// `nonce:id:theme:text`, so the distinct ids seen in published views are the
// resources that were acquired, published and — after every session stops —
// released.
export async function runExample({openPreview}) {
  const views=[],released=new Set();
  const observe=text=>{
    views.push(text);
    released.add(text.split(':')[1]);
  };

  const first=openPreview('Design review','light');
  observe(await first.waitView());
  first.setText('Revised draft');
  observe(await first.waitChange(views[views.length-1]));
  first.setTheme('dark');
  observe(await first.waitChange(views[views.length-1]));
  await first.stop();

  const second=openPreview('Second session','dark');
  observe(await second.waitView());
  second.setText('Second session, edited');
  observe(await second.waitChange(views[views.length-1]));
  await second.stop();

  return {views,released:released.size};
}
