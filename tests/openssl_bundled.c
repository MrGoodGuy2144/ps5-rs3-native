/* A TLS 1.3 handshake and data exchange over a local socket pair with the
 * bundled OpenSSL 1.1, loaded as two extra images. No 1.1 headers here, so the
 * few prototypes are written out. */
#include <pthread.h>
#include <stdio.h>
#include <string.h>
#include <sys/socket.h>
#include <unistd.h>
typedef void V;
extern V *EVP_PKEY_new(void), *RSA_new(void), *BN_new(void), *X509_new(void), *X509_get_subject_name(V*), *X509_getm_notBefore(V*), *X509_getm_notAfter(V*), *X509_get_serialNumber(V*), *EVP_sha256(void);
extern int BN_set_word(V*, unsigned long), RSA_generate_key_ex(V*, int, V*, V*), EVP_PKEY_assign(V*, int, V*), ASN1_INTEGER_set(V*, long), X509_NAME_add_entry_by_txt(V*, const char*, int, const char*, int, int, int), X509_set_issuer_name(V*, V*), X509_set_pubkey(V*, V*), X509_sign(V*, V*, V*);
extern V *X509_gmtime_adj(V*, long), *TLS_method(void), *SSL_CTX_new(V*), *SSL_new(V*), *SSL_CTX_get_cert_store(V*);
extern int SSL_CTX_use_certificate(V*, V*), SSL_CTX_use_PrivateKey(V*, V*), SSL_set_fd(V*, int), SSL_accept(V*), SSL_connect(V*), SSL_read(V*, V*, int), SSL_write(V*, const V*, int), SSL_shutdown(V*), X509_STORE_add_cert(V*, V*);
extern long SSL_get_verify_result(V*); extern void SSL_CTX_set_verify(V*, int, V*), SSL_free(V*), SSL_CTX_free(V*); extern const char *SSL_get_version(V*), *OpenSSL_version(int); extern V* SSL_get_current_cipher(V*); extern const char* SSL_CIPHER_get_name(V*);
static V *cert, *key; static int sv[2];
static void* server(void* p) { V* c = SSL_CTX_new(TLS_method()); SSL_CTX_use_certificate(c, cert); SSL_CTX_use_PrivateKey(c, key); V* s = SSL_new(c); SSL_set_fd(s, sv[0]); if (SSL_accept(s) != 1) return (void*)1;
  static char b[20000]; int n, total = 0; while (total < 100000 && (n = SSL_read(s, b, sizeof b)) > 0) { total += n; for (int i = 0; i < n; i++) b[i] ^= 1; SSL_write(s, b, n); } SSL_shutdown(s); SSL_free(s); SSL_CTX_free(c); return 0; }
int main(void) { V *r = RSA_new(), *e = BN_new(); BN_set_word(e, 65537); RSA_generate_key_ex(r, 2048, e, 0); key = EVP_PKEY_new(); EVP_PKEY_assign(key, 6, r);
  cert = X509_new(); ASN1_INTEGER_set(X509_get_serialNumber(cert), 1); X509_gmtime_adj(X509_getm_notBefore(cert), -60); X509_gmtime_adj(X509_getm_notAfter(cert), 3600); V* n = X509_get_subject_name(cert); X509_NAME_add_entry_by_txt(n, "CN", 0x1001, "test", -1, -1, 0); X509_set_issuer_name(cert, n); X509_set_pubkey(cert, key); printf("signed %d\n", X509_sign(cert, key, EVP_sha256()) > 0);
  socketpair(AF_UNIX, SOCK_STREAM, 0, sv); pthread_t t; pthread_create(&t, 0, server, 0);
  V* c = SSL_CTX_new(TLS_method()); X509_STORE_add_cert(SSL_CTX_get_cert_store(c), cert); SSL_CTX_set_verify(c, 1, 0); V* s = SSL_new(c); SSL_set_fd(s, sv[1]); int ok = SSL_connect(s);
  printf("%s | connect %d verify %ld %s %s\n", OpenSSL_version(0), ok, SSL_get_verify_result(s), SSL_get_version(s), SSL_CIPHER_get_name(SSL_get_current_cipher(s)));
  char b[10000], q[10000]; memset(b, 'a', sizeof b); int good = 0; for (int i = 0; i < 10; i++) { SSL_write(s, b, sizeof b); int g = 0, k; while (g < (int)sizeof q && (k = SSL_read(s, q + g, sizeof q - g)) > 0) g += k; good += g == sizeof q && q[0] == ('a' ^ 1) && q[9999] == q[0]; }
  printf("echoed %d\n", good); void* v; pthread_join(t, &v); printf("server %ld\n", (long)v); return 0; }
