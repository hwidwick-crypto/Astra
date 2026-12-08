#pragma once
// expand-ragemp-v2 wraps hot paths into VMProtect markers. Astra does not ship
// those protectors, so the markers expand to nothing and string encryption
// becomes the identity function.
#define NO_PROT 1

#define vm_lite_start
#define vm_lite_end
#define vm_hard_start
#define vm_hard_end
#define vm_hard2_start(name)
#define vm_hard2_end

#define str_crypt_start
#define str_crypt_end
#define wstr_crypt_start
#define wstr_crypt_end

#define _str_crypt(v) (v)
#define _wstr_crypt(v) (v)