/*	$OpenBSD: strlcpy.c,v 1.5 2001/05/13 15:40:16 deraadt Exp $	*/

/*
 * Copyright (c) 1998 Todd C. Miller <Todd.Miller@courtesan.com>
 * All rights reserved.
 *
 * Redistribution and use in source and binary forms, with or without
 * modification, are permitted provided that the following conditions
 * are met:
 * 1. Redistributions of source code must retain the above copyright
 *    notice, this list of conditions and the following disclaimer.
 * 2. Redistributions in binary form must reproduce the above copyright
 *    notice, this list of conditions and the following disclaimer in the
 *    documentation and/or other materials provided with the distribution.
 * 3. The name of the author may not be used to endorse or promote products
 *    derived from this software without specific prior written permission.
 *
 * THIS SOFTWARE IS PROVIDED ``AS IS'' AND ANY EXPRESS OR IMPLIED WARRANTIES,
 * INCLUDING, BUT NOT LIMITED TO, THE IMPLIED WARRANTIES OF MERCHANTABILITY
 * AND FITNESS FOR A PARTICULAR PURPOSE ARE DISCLAIMED.  IN NO EVENT SHALL
 * THE AUTHOR BE LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL,
 * EXEMPLARY, OR CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT LIMITED TO,
 * PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES; LOSS OF USE, DATA, OR PROFITS;
 * OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY OF LIABILITY,
 * WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT (INCLUDING NEGLIGENCE OR
 * OTHERWISE) ARISING IN ANY WAY OUT OF THE USE OF THIS SOFTWARE, EVEN IF
 * ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
 */

#if defined(LIBC_SCCS) && !defined(lint)
static char *rcsid =
	"$OpenBSD: strlcpy.c,v 1.5 2001/05/13 15:40:16 deraadt Exp $";
#endif /* LIBC_SCCS and not lint */

/* 引入头文件 */
#include "event2/event-config.h"
#include "evconfig-private.h"
#include <sys/types.h>

/* 如果系统没有定义 strlcpy 函数的宏，则定义一个内部的 strlcpy 实现 */
#ifndef EVENT__HAVE_STRLCPY
#include "strlcpy-internal.h"

/*
 * Copy src to string dst of size siz.  At most siz-1 characters
 * will be copied.  Always NUL terminates (unless siz == 0).
 * Returns strlen(src); if retval >= siz, truncation occurred.
 */

//   复制源字符串 src 到目标字符串 dst，并确保不会发生缓冲区溢出。
size_t
event_strlcpy_(dst, src, siz)
char *dst;		 /* 目标字符串 */
const char *src; /* 源字符串 */
size_t siz;		 /* 目标字符串大小 */
{
	// 建议标记语法：简单来说，告诉执行的编译器这些变量应该快缓冲中，
	//  register 是 C 语言中的一个关键字，表示希望编译器将某个变量存储在寄存器中，以提高访问速度。但编译器是否遵循这一建议取决于编译器的实现和优化。
	register char *d = dst;		  /* d 是目标字符串的指针 */
	register const char *s = src; /* s 是源字符串的指针 */
	register size_t n = siz;	  /* n 是目标字符串的大小 */

	/* 复制尽可能多的字符，直到目标缓冲区满 */
	if (n != 0 && --n != 0) {
		do {
			if ((*d++ = *s++) == 0) /* 如果源字符是空字符，停止复制 */
				break;
		} while (--n != 0);
	}

	/* 如果目标字符串空间不足，NUL 终止并遍历剩余的源字符串 */
	if (n == 0) {
		if (siz != 0)
			*d = '\0'; /* 确保目标字符串以 NUL 结束 */
		while (*s++)   /* 跳过源字符串的剩余部分 */
			;
	}

	/* 返回源字符串的长度，不包括 NUL */
	return (s - src - 1); /* 返回的长度不包括结尾的空字符 '\0' */
}
#endif /* EVENT__HAVE_STRLCPY */
