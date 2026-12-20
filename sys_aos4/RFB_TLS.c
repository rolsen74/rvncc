/* SPDX-License-Identifier: GPL-3.0-or-later */

#include "rVNCc.h"
#include "RFB_TLS.h"

#include <proto/amisslmaster.h>
#include <proto/amissl.h>
#include <libraries/amisslmaster.h>
#include <libraries/amissl.h>
#include <amissl/amissl.h>
#include <openssl/err.h>
#include <openssl/ssl.h>
#undef send
#undef recv

struct RVNCTLS {
	struct Library *masterBase;
	struct AmiSSLMasterIFace *master;
	struct AmiSSLIFace *ami;
	struct SignalSemaphore lock;
	struct Task *owner;
	struct Task *reader;
	int ownerInitialized;
	SSL_CTX *context;
	SSL *ssl;
};

static int use_ssl(struct RVNCTLS *tls)
{
	struct Task *task = FindTask(NULL);
	if (task == tls->owner || task == tls->reader)
		return 1;
	struct AmiSSLIFace *IAmiSSL = tls->ami;
	if (tls->reader || InitAmiSSL(TAG_DONE) != 0)
		return 0;
	tls->reader = task;
	return 1;
}

void RVNCTLSLeaveReader(struct RVNCTLS *tls)
{
	if (!tls)
		return;
	ObtainSemaphore(&tls->lock);
	if (tls->reader == FindTask(NULL)) {
		struct AmiSSLIFace *IAmiSSL = tls->ami;
		CleanupAmiSSLA(NULL);
		tls->reader = NULL;
	}
	ReleaseSemaphore(&tls->lock);
}

static int flush_records(struct RVNCTLS *tls, struct SocketIFace *socket, int fd, struct ClientNode *cn)
{
	struct AmiSSLIFace *IAmiSSL = tls->ami;
	BIO *output = SSL_get_wbio(tls->ssl);
	unsigned char data[4096];
	while (BIO_ctrl_pending(output)) {
		int size = BIO_read(output, data, sizeof(data));
		if (size <= 0)
			return 0;
		for (int sent = 0; sent < size;) {
			int count = RFBSendSocket(cn, socket, fd, data + sent, size - sent);
			if (count <= 0)
				return 0;
			sent += count;
		}
	}
	return 1;
}

void RVNCTLSClose(struct RVNCTLS *tls)
{
	if (!tls)
		return;
	struct AmiSSLIFace *IAmiSSL = tls->ami;
	if (IAmiSSL) {
		if (tls->ownerInitialized) {
			SSL_free(tls->ssl);
			SSL_CTX_free(tls->context);
			CleanupAmiSSLA(NULL);
		}
		struct AmiSSLMasterIFace *IAmiSSLMaster = tls->master;
		CloseAmiSSL();
	}
	if (tls->master)
		DropInterface((APTR)tls->master);
	if (tls->masterBase)
		CloseLibrary(tls->masterBase);
	free(tls);
}

struct RVNCTLS *RVNCTLSOpen(struct SocketIFace *socket, int fd,
	const char *expectedIP, const char *ca, const char *cert, const char *key,
	struct Config *cfg, struct ClientNode *cn)
{
	struct RVNCTLS *tls = calloc(1, sizeof(*tls));
	if (!tls)
		return NULL;
	tls->owner = FindTask(NULL);
	InitSemaphore(&tls->lock);
	tls->masterBase = OpenLibrary("amisslmaster.library", AMISSLMASTER_MIN_VERSION);
	if (!tls->masterBase)
		goto failed;
	struct AmiSSLMasterIFace *IAmiSSLMaster = (APTR)GetInterface(tls->masterBase, "main", 1, NULL);
	if (!IAmiSSLMaster)
		goto failed;
	tls->master = IAmiSSLMaster;
	if (OpenAmiSSLTags(AMISSL_CURRENT_VERSION, AmiSSL_UsesOpenSSLStructs, FALSE,
	    AmiSSL_InitAmiSSL, FALSE, AmiSSL_GetIAmiSSL, &tls->ami, TAG_DONE) != 0)
		goto failed;
	struct AmiSSLIFace *IAmiSSL = tls->ami;
	if (InitAmiSSL(TAG_DONE) != 0)
		goto failed;
	tls->ownerInitialized = 1;

	tls->context = SSL_CTX_new(expectedIP ? TLS_client_method() : TLS_server_method());
	if (!tls->context || !SSL_CTX_set_min_proto_version(tls->context, TLS1_2_VERSION))
		goto failed;
	SSL_CTX_set_options(tls->context, SSL_OP_NO_RENEGOTIATION);
	if (expectedIP) {
		if (!(ca && *ca ? SSL_CTX_load_verify_locations(tls->context, ca, NULL) :
		    SSL_CTX_set_default_verify_paths(tls->context)))
			goto failed;
		SSL_CTX_set_verify(tls->context, SSL_VERIFY_PEER, NULL);
	} else if (!SSL_CTX_use_certificate_chain_file(tls->context, cert) ||
	    !SSL_CTX_use_PrivateKey_file(tls->context, key, SSL_FILETYPE_PEM) ||
	    !SSL_CTX_check_private_key(tls->context)) {
		goto failed;
	}
	tls->ssl = SSL_new(tls->context);
	if (!tls->ssl)
		goto failed;
	BIO *input = BIO_new(BIO_s_mem());
	BIO *output = BIO_new(BIO_s_mem());
	if (!input || !output) {
		BIO_free(input);
		BIO_free(output);
		goto failed;
	}
	SSL_set_bio(tls->ssl, input, output);
	if (expectedIP) {
		if (!X509_VERIFY_PARAM_set1_ip_asc(SSL_get0_param(tls->ssl), expectedIP))
			goto failed;
		SSL_set_connect_state(tls->ssl);
	} else {
		SSL_set_accept_state(tls->ssl);
	}
	for (;;) {
		unsigned char buffer[4096];
		ERR_clear_error();
		int rc = SSL_do_handshake(tls->ssl);
		int error = rc == 1 ? SSL_ERROR_NONE : SSL_get_error(tls->ssl, rc);
		if (!flush_records(tls, socket, fd, cn))
			goto failed;
		if (rc == 1)
			return tls;
		if (error != SSL_ERROR_WANT_READ)
			goto failed;
		int size = RFBReceiveSocket(cfg, cn, socket, fd, buffer, sizeof(buffer), 0);
		if (size <= 0 || BIO_write(input, buffer, size) != size)
			goto failed;
	}

failed:
	RVNCTLSClose(tls);
	return NULL;
}

int RVNCTLSRead(struct RVNCTLS *tls, struct SocketIFace *socket, int fd,
	void *data, int length, int flags, struct Config *cfg, struct ClientNode *cn)
{
	struct AmiSSLIFace *IAmiSSL = tls->ami;
	int total = 0;
	while (total < length) {
		ObtainSemaphore(&tls->lock);
		if (!use_ssl(tls)) {
			ReleaseSemaphore(&tls->lock);
			return -1;
		}
		ERR_clear_error();
		int rc = (flags & MSG_PEEK) ? SSL_peek(tls->ssl, data, length) :
			SSL_read(tls->ssl, (unsigned char *)data + total, length - total);
		int error = rc > 0 ? SSL_ERROR_NONE : SSL_get_error(tls->ssl, rc);
		int flushed = flush_records(tls, socket, fd, cn);
		ReleaseSemaphore(&tls->lock);
		if (!flushed)
			return -1;
		if (rc > 0) {
			total += rc;
			if ((flags & MSG_PEEK) || !(flags & MSG_WAITALL))
				break;
		} else if (error == SSL_ERROR_WANT_READ) {
			unsigned char buffer[4096];
			int size = RFBReceiveSocket(cfg, cn, socket, fd, buffer, sizeof(buffer), 0);
			if (size <= 0)
				return total ? total : size;
			ObtainSemaphore(&tls->lock);
			int written = BIO_write(SSL_get_rbio(tls->ssl), buffer, size);
			ReleaseSemaphore(&tls->lock);
			if (written != size)
				return -1;
		} else {
			return error == SSL_ERROR_ZERO_RETURN ? total : -1;
		}
	}
	return total;
}

int RVNCTLSWrite(struct RVNCTLS *tls, struct SocketIFace *socket, int fd,
	const void *data, int length, struct ClientNode *cn)
{
	struct AmiSSLIFace *IAmiSSL = tls->ami;
	int total = 0;
	while (total < length) {
		int size = length - total;
		if (size > 16384)
			size = 16384;
		ObtainSemaphore(&tls->lock);
		ERR_clear_error();
		int rc = SSL_write(tls->ssl, (const unsigned char *)data + total, size);
		int flushed = rc > 0 && flush_records(tls, socket, fd, cn);
		ReleaseSemaphore(&tls->lock);
		if (!flushed)
			return -1;
		total += rc;
	}
	return total;
}

int RVNCTLSPending(struct RVNCTLS *tls)
{
	struct AmiSSLIFace *IAmiSSL = tls->ami;
	ObtainSemaphore(&tls->lock);
	// The BIO may already hold a record received alongside a previous message.
	int pending = use_ssl(tls) && (SSL_has_pending(tls->ssl) || BIO_ctrl_pending(SSL_get_rbio(tls->ssl)));
	ReleaseSemaphore(&tls->lock);
	return pending;
}
