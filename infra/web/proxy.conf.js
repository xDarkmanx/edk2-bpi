// Dev proxy of Angular (npm start) -> the aptly-gw container (:8081).
// aptly is not exposed: /api goes through the authentication gateway.
const PROXY_CONFIG = [
  {
    context: ['/api'],
    target: 'http://127.0.0.1:8081',
    secure: false,
    changeOrigin: true,
    cookieDomainRewrite: 'localhost',
  },
];

module.exports = PROXY_CONFIG;
