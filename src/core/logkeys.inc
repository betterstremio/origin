/* Who may read the logs people share from the app ("Share logs"): one line each, LOGKEY("public key", "who").
   The public key is a P-256 point (65 bytes, uncompressed) in base64, made by `node tools/logkey-gen.js`; the name is
   the person's GitHub handle (no quotes or backslashes). The app seals every shared log to every key listed here, so
   a line added here lets that person read the logs shared from the builds that follow, and the maintainer approves
   each addition in review (see .github/CODEOWNERS). A private key never goes in the repository. Keep the list short:
   at most LOGSEAL_MAX_RECIPIENTS lines (core/logseal.h). How to join it: docs/sharing-logs.md. */
LOGKEY("BC2NggONnNrDsIuCs7c75xh/CmsRGnX1o/iTG2M8R78IA/0lxMdkg9uUmuaqyEjq/Xt5wjoPfKqL8JYEupKD+4Y=", "betterstremio")
LOGKEY("BL1VhvjrhH3CMcS7h6MT2uxaGzyCt1wv72wRCaMaHOQyVTepgwMFaXXjtAm9dp3pw2C8ZSgfvL1yAD3NjXQlbBc=", "nesgarbo")
LOGKEY("BKFVAGEvR02NAspryryTbIBHfMSY9P4T/eiuT9WrNEo+K146WGFTqfnjBVOGw1Ci8ABBxNAIhy8hhO+zoxOTnbU=", "betterstremio-backup")
