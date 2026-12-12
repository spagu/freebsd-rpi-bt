PORTNAME=	freebsd-rpi-bt-kmod
DISTVERSION=	0.0.20261211
CATEGORIES=	net

MAINTAINER=	spagu@users.noreply.github.com
COMMENT=	Bluetooth drivers (ng_h4, rpibtaux, rpi5bt) for Raspberry Pi boards
WWW=		https://github.com/spagu/freebsd-rpi-bt

LICENSE=	BSD2CLAUSE CYPRESS
LICENSE_COMB=	multi
LICENSE_NAME_CYPRESS=	Cypress firmware licence
LICENSE_FILE_BSD2CLAUSE=	${WRKSRC}/LICENSE
LICENSE_FILE_CYPRESS=	${WRKSRC}/firmware/LICENCE.cypress
LICENSE_PERMS_CYPRESS=	dist-mirror no-dist-sell pkg-mirror no-pkg-sell auto-accept

ONLY_FOR_ARCHS=	aarch64
ONLY_FOR_ARCHS_REASON=	the radios sit on Raspberry Pi boards (arm64)

USES=		kmod

USE_GITHUB=	yes
GH_ACCOUNT=	spagu
GH_PROJECT=	freebsd-rpi-bt
GH_TAGNAME=	b3fa967939fcdd5455975e4c3c66725cb397a503

# The diagnostic modules rpibtmu and rpibtuart are not built: they are
# test tools, not part of the driver.
ALL_TARGET=	module module-pi5
# The top Makefile runs "cd driver && make" and then a second "cd" on the next
# line; under make -j one shell runs the whole recipe, so the second cd misses.
MAKE_JOBS_UNSAFE=	yes

# The patch files are in the source archive (firmware/, checked against
# tools/firmware.list by the project), so they are no extra distfiles.
FWDIR=		${PREFIX}/share/rpibt/firmware
FW_FILES=	BCM43430B0.hcd BCM43430A1.hcd BCM4345C0.hcd

do-install:
	${INSTALL_KLD} ${WRKSRC}/driver/ng_h4.ko \
		${WRKSRC}/driver/rpibtaux/rpibtaux.ko \
		${WRKSRC}/driver/rpi5bt/rpi5bt.ko ${STAGEDIR}${KMODDIR}/
	${MKDIR} ${STAGEDIR}${FWDIR}
	${INSTALL_DATA} ${FW_FILES:S|^|${WRKSRC}/firmware/broadcom/|} \
		${STAGEDIR}${FWDIR}/

.include <bsd.port.mk>
