/* Unknown index and unknown buffer size: the analysis must not guess, so no
 * certain ctuArrayIndex is produced for these.
 */
void leaf_unknown(int *p, int i)
{
    p[i] = 1;
}

void unknown_index(int x)
{
    int a[4] = {0};
    leaf_unknown(a, x);
}

void unknown_buffer(int *a)
{
    leaf_unknown(a, 4);
}
