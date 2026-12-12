from screening_preview import preview_cues

text = "1\r\n00:00:01,000 --> 00:00:02,300\r\nFirst gallery\r\n\r\n2\r\n00:00:02,500 --> 00:00:04,000\r\nNext exhibit"
parts = [text[:34], "", text[34:57], text[57:76], text[76:]]
print("whole:", [cue.content for cue in preview_cues(text)])
print("preview:", [cue.content for cue in preview_cues(parts)])
