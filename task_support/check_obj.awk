# Check the example actually produced OBJ geometry, including valid line references.
$1 == "v" {
  if (NF != 4) exit 1;
  for (i = 2; i <= 4; ++i)
    if ($i !~ /^[-+]?([0-9]+\.?[0-9]*|\.[0-9]+)([eE][-+]?[0-9]+)?$/) exit 1;
  vertices++; next
}
$1 == "l" {
  if (NF < 3) exit 1;
  for (i = 2; i <= NF; ++i)
    if ($i !~ /^[1-9][0-9]*$/ || $i > vertices) exit 1;
  lines++; next
}
END {
  if (vertices < 2 || lines < 1) exit 1;
  print "EXAMPLE_OBJ_OK vertices=" vertices " lines=" lines;
}
