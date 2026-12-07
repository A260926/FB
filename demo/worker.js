importScripts('/toolbox.bundle.js');
toolbox.options.cache.name='toolbox-demo-'+self.DEPLOYED_RELEASE;
toolbox.precache(['/app.js']);
toolbox.router.get('/app.js',toolbox.cacheOnly);
toolbox.router.get('/runtime.js',toolbox.networkFirst);
self.addEventListener('install',event=>event.waitUntil(self.skipWaiting()));
self.addEventListener('activate',event=>event.waitUntil(self.clients.claim()));
