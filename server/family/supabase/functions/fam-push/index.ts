// The Supabase side of push.js. Deployed without sign-in checks (see the top of push.js).
import { handle } from "./push.js";

Deno.serve((req) => handle(req, Deno.env.toObject(), fetch));
