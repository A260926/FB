import { streamTokenizer, tokenize } from '@csstools/css-tokenizer';
import assert from 'node:assert';
import fs from 'node:fs';

function streamed(chunks) {
	const tokens = [];
	const st = streamTokenizer({}, { onToken: (t) => tokens.push(t) });
	for (const c of chunks) {
		st.write(c);
	}
	st.end();
	return tokens;
}

{
	const css = 'a { color: red; } /* note */ b { margin: 0 auto }';
	assert.deepEqual(streamed([css]), tokenize({ css }));
	assert.deepEqual(streamed(['a { col', 'or: red; } /* no', 'te */ b { margin: 0 auto }']), tokenize({ css }));
}

{
	const css = fs.readFileSync('./test/community/open-props.css').toString();
	assert.deepEqual(streamed([css]), tokenize({ css }));
}
