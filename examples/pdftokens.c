//
// PDF content stream token dump program for PDFio.
//
// Copyright © 2026 by Michael R Sweet.
//
// Licensed under Apache License v2.0.  See the file "LICENSE" for more
// information.
//
// Usage:
//
//   ./pdftokens FILENAME.pdf
//
// Prints every token of every page content stream, one per line.  Bytes
// outside printable ASCII are shown as "\ooo".
//

#include <pdfio.h>
#include <stdio.h>
#include <string.h>


//
// 'error_cb()' - Report an error.
//

static bool				// O - `true` to continue
error_cb(pdfio_file_t *pdf,		// I - PDF file
         const char   *message,		// I - Error message
         void         *data)		// I - Callback data (unused)
{
  (void)pdf;
  (void)data;

  printf("! %s\n", message);

  return (true);
}


//
// 'main()' - Main entry.
//

int					// O - Exit status
main(int  argc,				// I - Number of command-line arguments
     char *argv[])			// I - Command-line arguments
{
  pdfio_file_t	*pdf;			// PDF file
  size_t	i, j,			// Looping vars
		num_pages,		// Number of pages
		num_streams;		// Number of streams for page
  pdfio_obj_t	*page;			// Current page
  pdfio_stream_t *st;			// Current content stream
  char		token[4096];		// Token buffer
  const unsigned char *ptr;		// Pointer into token
  size_t	count;			// Number of tokens


  if (argc != 2)
  {
    puts("Usage: pdftokens FILENAME.pdf");
    return (1);
  }

  if ((pdf = pdfioFileOpen(argv[1], NULL, NULL, error_cb, NULL)) == NULL)
    return (1);

  for (i = 0, num_pages = pdfioFileGetNumPages(pdf); i < num_pages; i ++)
  {
    if ((page = pdfioFileGetPage(pdf, i)) == NULL)
      continue;

    num_streams = pdfioPageGetNumStreams(page);

    for (j = 0; j < num_streams; j ++)
    {
      if ((st = pdfioPageOpenStream(page, j, true)) == NULL)
        continue;

      printf("# page %u stream %u\n", (unsigned)(i + 1), (unsigned)(j + 1));

      for (count = 0; pdfioStreamGetToken(st, token, sizeof(token)); count ++)
      {
        for (ptr = (const unsigned char *)token; *ptr; ptr ++)
        {
          if (*ptr < ' ' || *ptr >= 0x7f || *ptr == '\\')
            printf("\\%03o", *ptr);
          else
            putchar(*ptr);
        }

        putchar('\n');
      }

      printf("# %u tokens\n", (unsigned)count);

      pdfioStreamClose(st);
    }
  }

  pdfioFileClose(pdf);

  return (0);
}
