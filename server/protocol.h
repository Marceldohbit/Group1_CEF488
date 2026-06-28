#ifndef PROTOCOL_H
#define PROTOCOL_H

#include <stdint.h>

#define MAX_NICK_LEN   64
#define MAX_ROOM_LEN   64
#define MAX_MSG_LEN    4096
#define DEFAULT_ROOM   "general"
#define SERVER_PORT    9000

/* --- Client → Server commands --- */
/* NICK <nickname>                         set/change nickname             */
/* MSG <text>                              broadcast to current room       */
/* PRIVMSG <target> <text>                 private message                 */
/* JOIN <room>                             join or create a room           */
/* LEAVE                                   return to default room          */
/* HISTORY <n>                             last n messages in current room */
/* ROOMS                                   list all rooms                  */
/* USERS                                   list users in current room      */
/* QUIT                                    disconnect                      */

/* --- Server → Client messages --- */
/* OK <info>                               command accepted                */
/* ERROR <reason>                          command rejected                */
/* BROADCAST <nick>|<room>|<text>          public message                  */
/* PRIVATE <from>|<text>                   private message                 */
/* SYSTEM <text>                           server notice                   */
/* HISTORY <nick>|<ts>|<room>|<text>       history entry                   */
/* USERLIST <n1,n2,...>                    users in room                   */
/* ROOMLIST <r1,r2,...>                    active rooms                    */

#endif /* PROTOCOL_H */
