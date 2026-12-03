import {esbuildPlugin} from '@web/dev-server-esbuild';
import {playwrightLauncher} from '@web/test-runner-playwright';
export default {
 rootDir:'.',nodeResolve:{exportConditions:['production','default']},
 plugins:[esbuildPlugin({ts:true,target:'es2020'})],
 browsers:[playwrightLauncher({product:'chromium',launchOptions:{executablePath:process.env.CHROME_BIN || (process.platform==='darwin'?'/Applications/Google Chrome.app/Contents/MacOS/Google Chrome':undefined),args:['--no-sandbox']}})],
 testFramework:{config:{timeout:5000,retries:0}},
 testRunnerHtml:framework=>`<html lang="en-US"><body><script>window.process={env:{NODE_ENV:'production'}};</script><script type="module" src="${framework}"></script></body></html>`
};
