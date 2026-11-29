/* checkpoint_resume - demonstrate saving and resuming a FLAC encoder.
 *
 * Usage: checkpoint_resume <workdir> save|resume|verify
 *
 *   save    Generate deterministic PCM, encode the first part into
 *           stream.flac, write the encoder state to checkpoint.bin and the
 *           not-yet-encoded remainder to suffix.pcm, then exit.  The file
 *           stream.flac is *not* finished.
 *   resume  Read only checkpoint.bin and suffix.pcm, continue writing
 *           stream.flac, and finish it.  This process never reads the PCM
 *           that came before the save point.
 *   verify  Independently re-encode all PCM into reference.flac, compare it
 *           byte for byte with stream.flac, decode both and check the audio,
 *           and only then write a non-empty verified.txt.
 *
 * Uses only libFLAC and the C standard library.
 */

#include <FLAC/metadata.h>
#include <FLAC/stream_decoder.h>
#include <FLAC/stream_encoder.h>
#include <FLAC/stream_encoder_checkpoint.h>

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* One supported configuration. */
#define EX_CHANNELS 2
#define EX_BITS 16
#define EX_RATE 44100
#define EX_BLOCKSIZE 256
#define EX_TOTAL 4099u
#define EX_SPLIT 1003u       /* samples encoded before the save point */
#define EX_SEEKPOINTS 8u

#define CHECKPOINT_FILE "checkpoint.bin"
#define STREAM_FILE "stream.flac"
#define SUFFIX_FILE "suffix.pcm"
#define REFERENCE_FILE "reference.flac"
#define VERIFIED_FILE "verified.txt"

#define MAX_PATH 4096

static int make_path(char *out, size_t capacity, const char *dir, const char *name)
{
	size_t dlen = strlen(dir);
	size_t nlen = strlen(name);
	if(dlen + 1 + nlen + 1 > capacity)
		return 0;
	memcpy(out, dir, dlen);
	out[dlen] = '/';
	memcpy(out + dlen + 1, name, nlen + 1);
	return 1;
}

static int32_t sample_value(unsigned frame, unsigned channel)
{
	int32_t limit = (int32_t)((1u << (EX_BITS - 1)) - 1);
	int32_t span = 2 * limit + 1;
	int32_t v = (int32_t)((frame * 47u + (frame % 23u) * 211u + channel * 9001u) % (unsigned)span);
	return v - limit;
}

/* Fill an interleaved buffer with the deterministic fixture [first,last). */
static void fill_pcm(int32_t *pcm, unsigned first, unsigned last)
{
	unsigned i, c;
	for(i = first; i < last; i++)
		for(c = 0; c < EX_CHANNELS; c++)
			pcm[(size_t)(i - first) * EX_CHANNELS + c] = sample_value(i, c);
}

/* ---- encoder output callbacks ------------------------------------------- */

struct file_sink {
	FILE *file;
};

static FLAC__StreamEncoderWriteStatus file_write(const FLAC__StreamEncoder *encoder, const FLAC__byte buffer[], size_t bytes, uint32_t samples, uint32_t frame, void *client)
{
	struct file_sink *sink = client;
	(void)encoder; (void)samples; (void)frame;
	if(fwrite(buffer, 1, bytes, sink->file) != bytes)
		return FLAC__STREAM_ENCODER_WRITE_STATUS_FATAL_ERROR;
	return FLAC__STREAM_ENCODER_WRITE_STATUS_OK;
}

static FLAC__StreamEncoderSeekStatus file_seek(const FLAC__StreamEncoder *encoder, FLAC__uint64 offset, void *client)
{
	struct file_sink *sink = client;
	(void)encoder;
	if(fseeko(sink->file, (off_t)offset, SEEK_SET) != 0)
		return FLAC__STREAM_ENCODER_SEEK_STATUS_ERROR;
	return FLAC__STREAM_ENCODER_SEEK_STATUS_OK;
}

static FLAC__StreamEncoderTellStatus file_tell(const FLAC__StreamEncoder *encoder, FLAC__uint64 *offset, void *client)
{
	struct file_sink *sink = client;
	off_t pos;
	(void)encoder;
	pos = ftello(sink->file);
	if(pos < 0)
		return FLAC__STREAM_ENCODER_TELL_STATUS_ERROR;
	*offset = (FLAC__uint64)pos;
	return FLAC__STREAM_ENCODER_TELL_STATUS_OK;
}

/* ---- shared encoder settings -------------------------------------------- */

/* Builds a configured, uninitialized encoder with the demo SEKTABLE attached.
 * The caller owns both the encoder and the seektable object and must delete
 * the seektable after the encoder. */
static FLAC__StreamEncoder *build_encoder(FLAC__StreamMetadata **seektable_out)
{
	FLAC__StreamEncoder *encoder = FLAC__stream_encoder_new();
	FLAC__StreamMetadata *seektable;

	*seektable_out = 0;
	if(!encoder)
		return 0;
	if(!FLAC__stream_encoder_set_compression_level(encoder, 5) ||
	   !FLAC__stream_encoder_set_channels(encoder, EX_CHANNELS) ||
	   !FLAC__stream_encoder_set_bits_per_sample(encoder, EX_BITS) ||
	   !FLAC__stream_encoder_set_sample_rate(encoder, EX_RATE) ||
	   !FLAC__stream_encoder_set_blocksize(encoder, EX_BLOCKSIZE) ||
	   !FLAC__stream_encoder_set_verify(encoder, 0) ||
	   !FLAC__stream_encoder_set_total_samples_estimate(encoder, EX_TOTAL)) {
		FLAC__stream_encoder_delete(encoder);
		return 0;
	}
	seektable = FLAC__metadata_object_new(FLAC__METADATA_TYPE_SEEKTABLE);
	if(!seektable ||
	   !FLAC__metadata_object_seektable_template_append_spaced_points(seektable, EX_SEEKPOINTS, EX_TOTAL) ||
	   !FLAC__stream_encoder_set_metadata(encoder, &seektable, 1)) {
		if(seektable)
			FLAC__metadata_object_delete(seektable);
		FLAC__stream_encoder_delete(encoder);
		return 0;
	}
	*seektable_out = seektable;
	return encoder;
}

/* ---- save ---------------------------------------------------------------- */

static int cmd_save(const char *dir)
{
	char stream_path[MAX_PATH], state_path[MAX_PATH], suffix_path[MAX_PATH];
	FLAC__StreamMetadata *seektable = 0;
	FLAC__StreamEncoder *encoder = 0;
	FLAC__byte *state = 0;
	int32_t *pcm = 0;
	struct file_sink sink;
	size_t state_size;
	unsigned i;
	int ok = 0;

	if(!make_path(stream_path, sizeof(stream_path), dir, STREAM_FILE) ||
	   !make_path(state_path, sizeof(state_path), dir, CHECKPOINT_FILE) ||
	   !make_path(suffix_path, sizeof(suffix_path), dir, SUFFIX_FILE)) {
		fprintf(stderr, "ERROR: path too long\n");
		return 1;
	}
	sink.file = fopen(stream_path, "w+b");
	if(!sink.file) {
		fprintf(stderr, "ERROR: cannot create %s\n", stream_path);
		return 1;
	}
	encoder = build_encoder(&seektable);
	if(!encoder ||
	   FLAC__stream_encoder_init_stream(encoder, file_write, file_seek, file_tell, 0, &sink) != FLAC__STREAM_ENCODER_INIT_STATUS_OK) {
		fprintf(stderr, "ERROR: encoder init failed\n");
		goto done;
	}
	pcm = malloc(sizeof(int32_t) * EX_SPLIT * EX_CHANNELS);
	if(!pcm) {
		fprintf(stderr, "ERROR: out of memory\n");
		goto done;
	}
	fill_pcm(pcm, 0, EX_SPLIT);
	if(!FLAC__stream_encoder_process_interleaved(encoder, pcm, EX_SPLIT)) {
		fprintf(stderr, "ERROR: encoding failed\n");
		goto done;
	}

	state_size = FLAC__stream_encoder_checkpoint_size(encoder);
	if(state_size == 0) {
		fprintf(stderr, "ERROR: encoder is not checkpointable\n");
		goto done;
	}
	state = malloc(state_size);
	if(!state) {
		fprintf(stderr, "ERROR: out of memory\n");
		goto done;
	}
	if(!FLAC__stream_encoder_checkpoint_write(encoder, state, state_size)) {
		fprintf(stderr, "ERROR: could not write checkpoint\n");
		goto done;
	}

	/* Persist the state. */
	{
		FILE *f = fopen(state_path, "wb");
		if(!f || fwrite(state, 1, state_size, f) != state_size) {
			if(f)
				fclose(f);
			fprintf(stderr, "ERROR: could not save %s\n", state_path);
			goto done;
		}
		fclose(f);
	}

	/* Persist the not-yet-encoded remainder as raw little-endian PCM. */
	{
		FILE *f = fopen(suffix_path, "wb");
		int good = f != 0;
		unsigned remaining = EX_TOTAL - EX_SPLIT;
		if(good) {
			free(pcm);
			pcm = malloc(sizeof(int32_t) * remaining * EX_CHANNELS);
			good = pcm != 0;
		}
		if(good) {
			fill_pcm(pcm, EX_SPLIT, EX_TOTAL);
			for(i = 0; i < remaining * EX_CHANNELS; i++) {
				FLAC__int32 v = pcm[i];
				FLAC__byte bytes[4];
				bytes[0] = (FLAC__byte)(v >> 0);
				bytes[1] = (FLAC__byte)(v >> 8);
				bytes[2] = (FLAC__byte)(v >> 16);
				bytes[3] = (FLAC__byte)(v >> 24);
				if(fwrite(bytes, 1, 4, f) != 4) {
					good = 0;
					break;
				}
			}
		}
		if(f && fclose(f) != 0)
			good = 0;
		if(!good) {
			fprintf(stderr, "ERROR: could not save %s\n", suffix_path);
			goto done;
		}
	}
	ok = 1;

done:
	if(sink.file)
		fclose(sink.file);
	if(encoder)
		FLAC__stream_encoder_delete(encoder);
	if(seektable)
		FLAC__metadata_object_delete(seektable);
	free(state);
	free(pcm);
	if(ok)
		printf("SAVED split=%u state_bytes=%zu\n", EX_SPLIT, state_size);
	return ok ? 0 : 1;
}

/* ---- resume -------------------------------------------------------------- */

static int load_file(const char *path, FLAC__byte **data, size_t *size)
{
	FILE *f = fopen(path, "rb");
	long length;
	FLAC__byte *buffer;
	*data = 0;
	*size = 0;
	if(!f)
		return 0;
	if(fseek(f, 0, SEEK_END) != 0 || (length = ftell(f)) < 0 || fseek(f, 0, SEEK_SET) != 0) {
		fclose(f);
		return 0;
	}
	buffer = malloc((size_t)length ? (size_t)length : 1);
	if(!buffer) {
		fclose(f);
		return 0;
	}
	if(length > 0 && fread(buffer, 1, (size_t)length, f) != (size_t)length) {
		free(buffer);
		fclose(f);
		return 0;
	}
	fclose(f);
	*data = buffer;
	*size = (size_t)length;
	return 1;
}

static int cmd_resume(const char *dir)
{
	char stream_path[MAX_PATH], state_path[MAX_PATH], suffix_path[MAX_PATH];
	FLAC__StreamEncoder *encoder = 0;
	FLAC__StreamMetadata *seektable = 0;
	FLAC__byte *state = 0, *suffix = 0;
	size_t state_size = 0, suffix_size = 0;
	FLAC__uint64 resume_offset = 0;
	FLAC__int32 *pcm = 0;
	struct file_sink sink;
	unsigned remaining, i;
	int ok = 0;

	if(!make_path(stream_path, sizeof(stream_path), dir, STREAM_FILE) ||
	   !make_path(state_path, sizeof(state_path), dir, CHECKPOINT_FILE) ||
	   !make_path(suffix_path, sizeof(suffix_path), dir, SUFFIX_FILE)) {
		fprintf(stderr, "ERROR: path too long\n");
		return 1;
	}
	if(!load_file(state_path, &state, &state_size)) {
		fprintf(stderr, "ERROR: cannot read %s\n", state_path);
		return 1;
	}
	if(!load_file(suffix_path, &suffix, &suffix_size)) {
		fprintf(stderr, "ERROR: cannot read %s\n", suffix_path);
		goto done;
	}
	remaining = EX_TOTAL - EX_SPLIT;
	if(suffix_size != (size_t)remaining * EX_CHANNELS * 4) {
		fprintf(stderr, "ERROR: unexpected suffix size\n");
		goto done;
	}

	sink.file = fopen(stream_path, "r+b");
	if(!sink.file) {
		fprintf(stderr, "ERROR: cannot open %s\n", stream_path);
		goto done;
	}
	/* Open at the save point, which is the current end of the file. */
	{
		off_t end;
		if(fseek(sink.file, 0, SEEK_END) != 0 || (end = ftell(sink.file)) < 0) {
			fprintf(stderr, "ERROR: cannot determine file size\n");
			goto done;
		}
		resume_offset = (FLAC__uint64)end;
	}

	encoder = FLAC__stream_encoder_checkpoint_resume(state, state_size, resume_offset, file_write, file_seek, file_tell, 0, &sink);
	if(!encoder) {
		fprintf(stderr, "ERROR: could not resume encoder\n");
		goto done;
	}

	pcm = malloc(sizeof(FLAC__int32) * remaining * EX_CHANNELS);
	if(!pcm) {
		fprintf(stderr, "ERROR: out of memory\n");
		goto done;
	}
	for(i = 0; i < remaining * EX_CHANNELS; i++) {
		const FLAC__byte *b = suffix + (size_t)i * 4;
		pcm[i] = (FLAC__int32)((FLAC__uint32)b[0] | ((FLAC__uint32)b[1] << 8) | ((FLAC__uint32)b[2] << 16) | ((FLAC__uint32)b[3] << 24));
	}
	if(!FLAC__stream_encoder_process_interleaved(encoder, pcm, remaining)) {
		fprintf(stderr, "ERROR: encoding suffix failed\n");
		goto done;
	}
	if(!FLAC__stream_encoder_finish(encoder)) {
		fprintf(stderr, "ERROR: finish failed\n");
		goto done;
	}
	ok = 1;

done:
	if(sink.file)
		fclose(sink.file);
	if(encoder)
		FLAC__stream_encoder_delete(encoder);
	if(seektable)
		FLAC__metadata_object_delete(seektable);
	free(state);
	free(suffix);
	free(pcm);
	if(ok)
		printf("RESUMED from offset %llu\n", (unsigned long long)resume_offset);
	return ok ? 0 : 1;
}

/* ---- verify -------------------------------------------------------------- */

/* Encodes the whole fixture into `path` in one uninterrupted pass. */
static int encode_reference(const char *path)
{
	FLAC__StreamMetadata *seektable = 0;
	FLAC__StreamEncoder *encoder;
	struct file_sink sink;
	FLAC__int32 *pcm;
	int ok = 0;

	sink.file = fopen(path, "w+b");
	if(!sink.file)
		return 0;
	encoder = build_encoder(&seektable);
	if(!encoder ||
	   FLAC__stream_encoder_init_stream(encoder, file_write, file_seek, file_tell, 0, &sink) != FLAC__STREAM_ENCODER_INIT_STATUS_OK)
		goto done;
	pcm = malloc(sizeof(FLAC__int32) * EX_TOTAL * EX_CHANNELS);
	if(!pcm)
		goto done;
	fill_pcm(pcm, 0, EX_TOTAL);
	if(!FLAC__stream_encoder_process_interleaved(encoder, pcm, EX_TOTAL) ||
	   !FLAC__stream_encoder_finish(encoder)) {
		free(pcm);
		goto done;
	}
	free(pcm);
	ok = 1;

done:
	fclose(sink.file);
	if(encoder)
		FLAC__stream_encoder_delete(encoder);
	if(seektable)
		FLAC__metadata_object_delete(seektable);
	return ok;
}

/* ---- decoding ------------------------------------------------------------ */

struct decode_ctx {
	FILE *file;
	FLAC__uint64 length;
	FLAC__int32 *pcm;
	unsigned frames;
	int bad;
};

static FLAC__StreamDecoderReadStatus dec_read(const FLAC__StreamDecoder *d, FLAC__byte buffer[], size_t *bytes, void *client)
{
	struct decode_ctx *ctx = client;
	size_t got;
	(void)d;
	got = fread(buffer, 1, *bytes, ctx->file);
	*bytes = got;
	if(got == 0)
		return feof(ctx->file) ? FLAC__STREAM_DECODER_READ_STATUS_END_OF_STREAM : FLAC__STREAM_DECODER_READ_STATUS_ABORT;
	return FLAC__STREAM_DECODER_READ_STATUS_CONTINUE;
}

static FLAC__StreamDecoderSeekStatus dec_seek(const FLAC__StreamDecoder *d, FLAC__uint64 offset, void *client)
{
	struct decode_ctx *ctx = client;
	(void)d;
	return fseeko(ctx->file, (off_t)offset, SEEK_SET) == 0 ? FLAC__STREAM_DECODER_SEEK_STATUS_OK : FLAC__STREAM_DECODER_SEEK_STATUS_ERROR;
}

static FLAC__StreamDecoderTellStatus dec_tell(const FLAC__StreamDecoder *d, FLAC__uint64 *offset, void *client)
{
	struct decode_ctx *ctx = client;
	off_t pos;
	(void)d;
	pos = ftello(ctx->file);
	if(pos < 0)
		return FLAC__STREAM_DECODER_TELL_STATUS_ERROR;
	*offset = (FLAC__uint64)pos;
	return FLAC__STREAM_DECODER_TELL_STATUS_OK;
}

static FLAC__StreamDecoderLengthStatus dec_length(const FLAC__StreamDecoder *d, FLAC__uint64 *length, void *client)
{
	struct decode_ctx *ctx = client;
	(void)d;
	*length = ctx->length;
	return FLAC__STREAM_DECODER_LENGTH_STATUS_OK;
}

static FLAC__bool dec_eof(const FLAC__StreamDecoder *d, void *client)
{
	struct decode_ctx *ctx = client;
	(void)d;
	return ftello(ctx->file) >= (off_t)ctx->length;
}

static FLAC__StreamDecoderWriteStatus dec_write(const FLAC__StreamDecoder *d, const FLAC__Frame *frame, const FLAC__int32 *const buffer[], void *client)
{
	struct decode_ctx *ctx = client;
	unsigned i, c;
	(void)d;
	if(frame->header.channels != EX_CHANNELS || frame->header.bits_per_sample != EX_BITS) {
		ctx->bad = 1;
		return FLAC__STREAM_DECODER_WRITE_STATUS_ABORT;
	}
	if(ctx->frames + frame->header.blocksize > EX_TOTAL) {
		ctx->bad = 1;
		return FLAC__STREAM_DECODER_WRITE_STATUS_ABORT;
	}
	for(i = 0; i < frame->header.blocksize; i++)
		for(c = 0; c < EX_CHANNELS; c++)
			ctx->pcm[(size_t)(ctx->frames + i) * EX_CHANNELS + c] = buffer[c][i];
	ctx->frames += frame->header.blocksize;
	return FLAC__STREAM_DECODER_WRITE_STATUS_CONTINUE;
}

static void dec_metadata(const FLAC__StreamDecoder *d, const FLAC__StreamMetadata *metadata, void *client)
{
	(void)d; (void)metadata; (void)client;
}

static void dec_error(const FLAC__StreamDecoder *d, FLAC__StreamDecoderErrorStatus status, void *client)
{
	(void)d; (void)status;
	((struct decode_ctx *)client)->bad = 1;
}

/* Decodes `path` and confirms the samples match the fixture. */
static int decode_and_check(const char *path)
{
	struct decode_ctx ctx;
	FLAC__StreamDecoder *decoder;
	unsigned i, c;
	int ok = 0;

	memset(&ctx, 0, sizeof(ctx));
	ctx.file = fopen(path, "rb");
	if(!ctx.file)
		return 0;
	if(fseek(ctx.file, 0, SEEK_END) != 0 || (ctx.length = (FLAC__uint64)ftello(ctx.file)) == 0 || fseek(ctx.file, 0, SEEK_SET) != 0) {
		fclose(ctx.file);
		return 0;
	}
	ctx.pcm = malloc(sizeof(FLAC__int32) * EX_TOTAL * EX_CHANNELS);
	if(!ctx.pcm) {
		fclose(ctx.file);
		return 0;
	}
	decoder = FLAC__stream_decoder_new();
	if(!decoder) {
		free(ctx.pcm);
		fclose(ctx.file);
		return 0;
	}
	FLAC__stream_decoder_set_md5_checking(decoder, 1);
	if(FLAC__stream_decoder_init_stream(decoder, dec_read, dec_seek, dec_tell, dec_length, dec_eof, dec_write, dec_metadata, dec_error, &ctx) != FLAC__STREAM_DECODER_INIT_STATUS_OK)
		goto done;
	if(!FLAC__stream_decoder_process_until_end_of_stream(decoder))
		goto done;
	if(ctx.frames != EX_TOTAL || ctx.bad)
		goto done;
	for(i = 0; i < EX_TOTAL; i++)
		for(c = 0; c < EX_CHANNELS; c++)
			if(ctx.pcm[(size_t)i * EX_CHANNELS + c] != sample_value(i, c))
				goto done;
	ok = 1;

done:
	FLAC__stream_decoder_delete(decoder);
	free(ctx.pcm);
	fclose(ctx.file);
	return ok;
}

static int files_equal(const char *a, const char *b)
{
	FILE *fa = fopen(a, "rb"), *fb = fopen(b, "rb");
	int equal = 0;
	if(!fa || !fb)
		goto done;
	for(;;) {
		unsigned char ba[8192], bb[8192];
		size_t na = fread(ba, 1, sizeof(ba), fa);
		size_t nb = fread(bb, 1, sizeof(bb), fb);
		if(na != nb || memcmp(ba, bb, na) != 0)
			goto done;
		if(na == 0) {
			equal = 1;
			break;
		}
	}
done:
	if(fa)
		fclose(fa);
	if(fb)
		fclose(fb);
	return equal;
}

static int cmd_verify(const char *dir)
{
	char stream_path[MAX_PATH], reference_path[MAX_PATH], verified_path[MAX_PATH];
	int ok = 0;

	if(!make_path(stream_path, sizeof(stream_path), dir, STREAM_FILE) ||
	   !make_path(reference_path, sizeof(reference_path), dir, REFERENCE_FILE) ||
	   !make_path(verified_path, sizeof(verified_path), dir, VERIFIED_FILE)) {
		fprintf(stderr, "ERROR: path too long\n");
		return 1;
	}
	if(!encode_reference(reference_path)) {
		fprintf(stderr, "ERROR: could not build reference\n");
		return 1;
	}
	if(!files_equal(stream_path, reference_path)) {
		fprintf(stderr, "ERROR: resumed stream differs from reference\n");
		return 1;
	}
	if(!decode_and_check(stream_path) || !decode_and_check(reference_path)) {
		fprintf(stderr, "ERROR: decoded audio mismatch\n");
		return 1;
	}
	{
		FILE *f = fopen(verified_path, "wb");
		if(!f) {
			fprintf(stderr, "ERROR: cannot create %s\n", verified_path);
			return 1;
		}
		if(fprintf(f, "checkpoint resume verified: %u samples, %u channels, %u Hz, %u bits\n", EX_TOTAL, EX_CHANNELS, EX_RATE, EX_BITS) <= 0 || fclose(f) != 0) {
			fprintf(stderr, "ERROR: cannot write %s\n", verified_path);
			return 1;
		}
	}
	ok = 1;
	if(ok)
		printf("VERIFIED\n");
	return ok ? 0 : 1;
}

/* ---- driver -------------------------------------------------------------- */

/* Remove artifacts from a previous run so verify cannot be fooled by stale
 * files. */
static void clean_outputs(const char *dir)
{
	static const char *names[] = {CHECKPOINT_FILE, STREAM_FILE, SUFFIX_FILE, REFERENCE_FILE, VERIFIED_FILE};
	char path[MAX_PATH];
	size_t i;
	for(i = 0; i < sizeof(names) / sizeof(names[0]); i++) {
		if(make_path(path, sizeof(path), dir, names[i]))
			remove(path);
	}
}

int main(int argc, char *argv[])
{
	const char *command;
	if(argc != 3) {
		fprintf(stderr, "usage: %s <workdir> save|resume|verify\n", argv[0]);
		return 1;
	}
	/* Accept either "<workdir> <command>" or "<command> <workdir>". */
	if(!strcmp(argv[1], "save") || !strcmp(argv[1], "resume") || !strcmp(argv[1], "verify")) {
		command = argv[1];
		argv[1] = argv[2];
	}
	else {
		command = argv[2];
	}
	if(!strcmp(command, "save")) {
		clean_outputs(argv[1]);
		return cmd_save(argv[1]);
	}
	if(!strcmp(command, "resume"))
		return cmd_resume(argv[1]);
	if(!strcmp(command, "verify")) {
		/* Keep stream.flac and checkpoint.bin; only refresh derived files. */
		char path[MAX_PATH];
		if(make_path(path, sizeof(path), argv[1], REFERENCE_FILE))
			remove(path);
		if(make_path(path, sizeof(path), argv[1], VERIFIED_FILE))
			remove(path);
		return cmd_verify(argv[1]);
	}
	fprintf(stderr, "ERROR: unknown command '%s'\n", command);
	return 1;
}
