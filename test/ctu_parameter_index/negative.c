/* Negative index: the index parameter is decremented before the access, so the
 * access lands before the start of the buffer.
 */
void leaf_negative(int *p, int i)
{
    p[i - 1] = 1;
}

void negative_entry(void)
{
    int a[4] = {0};
    leaf_negative(a, 0);
}
