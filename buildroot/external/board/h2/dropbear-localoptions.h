/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Additional terms under GPLv3 section 7: see LICENSE. */
/*
 * dropbear without what an SSH login to the H2 doesn't use (appended to its
 * localoptions.h; fathom_h2_defconfig). Key exchange stays ML-KEM768 (what
 * OpenSSH 10 prefers and warns without) and curve25519; the NIST-curve and
 * sntrup761 exchanges go (every client that offers them offers curve25519
 * too). Agent forwarding goes, and remote TCP forwarding (ssh -R: a port on
 * the H2 handed to the client; nothing here uses it; the review's decision 10,
 * 2026-12-01). Local forwarding (ssh -L) stays. Users' RSA, Ed25519, ECDSA and
 * security-key keys all still log in; the host key is Ed25519 (fathom-ssh).
 */
#define DROPBEAR_ECDH 0
#define DROPBEAR_SNTRUP761 0
#define DROPBEAR_SVR_AGENTFWD 0
#define DROPBEAR_SVR_REMOTETCPFWD 0
