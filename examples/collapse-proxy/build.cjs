const webpack = require('webpack');
const config = require('./webpack.config.cjs');

webpack(config, (err, stats) => {
  if (err) {
    console.error(err);
    process.exit(1);
  }

  if (stats.hasErrors()) {
    stats.toJson().errors.forEach(error => console.error(error.message || error));
    process.exit(1);
  }

  console.log(stats.toString({ colors: false, modules: false }));
});
