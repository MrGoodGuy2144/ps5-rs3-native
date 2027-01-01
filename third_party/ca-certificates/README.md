`cacert.pem` is Mozilla's list of certificate authorities, unchanged, as curl.se publishes it (https://curl.se/docs/caextract.html,
MPL-2.0). The client checks Jagex's servers against it. To renew it: download it again and compare with `cacert.pem.sha256` there.
