# CI pixel data & FTP cert

The Linux Release workflow downloads the private pixel assets listed in
`manifest-list.txt` from FTPS (`ftp://cfrankb.com/files/cs3-mapedit/data/pixels`,
explicit TLS on port 21) into `src/data/pixels/`. The files are gitignored;
only the CI job needs them remotely.

Repo secrets: `FTP_USER`, `FTP_PASS`.
Trust anchor: `.github/certs/cfrankb-ftp.pem` (the self-signed server cert).

## Recipe: update the pem

When the FTP server cert is (re)generated, CI fails with curl exit 60.

1. Regenerate the cert on the server (keep the hostname in CN/SAN):

   ```bash
   sudo openssl req -x509 -nodes -days 825 -newkey rsa:2048 \
     -keyout /etc/ssl/private/vsftpd.pem -out /etc/ssl/private/vsftpd.pem \
     -subj "/CN=cfrankb.com" -addext "subjectAltName=DNS:cfrankb.com"
   sudo systemctl restart vsftpd
   ```

2. Refresh the committed pem from anywhere with network access:

   ```bash
   echo | openssl s_client -starttls ftp -connect cfrankb.com:21 2>/dev/null \
     | openssl x509 > .github/certs/cfrankb-ftp.pem
   ```

3. Verify locally (exit 67 = login denied = TLS fully verified, that's a pass):

   ```bash
   curl -s --ssl-reqd --cacert .github/certs/cfrankb-ftp.pem \
     'ftp://cfrankb.com/files/cs3-mapedit/data/pixels/manifest-list.txt' -o /dev/null; echo $?
   ```

4. Commit the new pem.

## Adding a pixel file

Upload it to the server dir, add its name to `manifest-list.txt` there.
Nothing in the repo changes.
