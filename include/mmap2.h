#include <stddef.h>
/* 映射视图：把文件的 [off, off+len) 这段映射成可读写。
 * 映射成功后视图字节 p[0..len) 就是文件的 [off, off+len)，范围之外没有可写字节。
 * 同一段文件被重复映射时拿到的是同一片字节，一处写入另一处立即可见。 */
typedef struct { unsigned char *p; long len; int prot; } mm_t;
/* 成功返回 1；参数非法（prot 非法、偏移或长度越界、长度为负）返回 0，
 * 此时视图置空，后续 mm_write 一律失败。 */
int mm_map(mm_t *m, unsigned char *base, long off, long len, int prot);
/* 成功返回 1 并写入；prot 无写权限、at 为负或 at 不在 [0,len) 时返回 0，
 * 返回 0 时不写任何字节。 */
int mm_write(mm_t *m, long at, unsigned char v);
/* 映射表里这段文件（base,off,len 完全相同）被映射的次数；无记录返回 0。 */
long mm_map_count(const unsigned char *base, long off, long len);
