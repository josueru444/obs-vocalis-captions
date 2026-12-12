#pragma once

// ════════════════════════════════════════════════════════════════════════════════════════
//                    CONFIGURACIÓN DE CREDENCIALES DE TWITCH OAUTH
// ════════════════════════════════════════════════════════════════════════════════════════
//
// PASOS PARA OBTENER TU CLIENT ID Y CLIENT SECRET:
// 1. Inicia sesión en: https://dev.twitch.tv/console/apps
// 2. Haz clic en "Register Your Application" (o selecciona una existente).
// 3. Configura:
//    - Name: Vocalis Captions (o el nombre de tu preferencia)
//    - OAuth Redirect URLs: http://localhost:18942/callback   <-- (¡MUY IMPORTANTE!)
//    - Category: Application Integration (o Extension)
// 4. Haz clic en "Create".
// 5. En la página de gestión de tu aplicación, copia tu "Client ID".
// 6. Haz clic en "New Secret" para generar tu "Client Secret".
// 7. Pégalos aquí abajo entre las comillas:
// ════════════════════════════════════════════════════════════════════════════════════════

#ifndef VOCALIS_TWITCH_CLIENT_ID
#define VOCALIS_TWITCH_CLIENT_ID "ypb9e4ra57yjxwflqijpyix99mwinn"
#endif

#ifndef VOCALIS_TWITCH_REDIRECT_PORT
#define VOCALIS_TWITCH_REDIRECT_PORT 18942
#endif

#ifndef VOCALIS_TWITCH_REDIRECT_URI
#define VOCALIS_TWITCH_REDIRECT_URI "http://localhost:18942/callback"
#endif

#ifndef VOCALIS_TWITCH_SCOPES
#define VOCALIS_TWITCH_SCOPES "user:read:email"
#endif
