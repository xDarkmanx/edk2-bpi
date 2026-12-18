// Dev-прокси Angular (npm run start) → backend-контейнер aptly-gw (:8081).
// aptly наружу не торчит: /api идёт через auth-гейтвей.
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
