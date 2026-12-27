// yarn node desktop/Tools/phone_art.cjs
const {resolve} = require('node:path');
const sharp = require(require.resolve('sharp', {paths: [require.resolve('next')]}));
for (const name of ['PhoneAtlas', 'PhoneHorizon']) {
  sharp(resolve(__dirname, '../Art', name + '.svg'))
    .png().toFile(resolve(__dirname, '../Saved/CoastalSources', name + '.png'));
}
