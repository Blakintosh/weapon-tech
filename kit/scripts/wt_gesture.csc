// weapon_tech gestures from CSC (docs/CONFIG_REFERENCE.md section 13). Copy into your map's scripts folder, add it to the
// zone (scriptparsetree,scripts/zm/wt_gesture.csc) and #using it. Needs gesture_enable=1 in weapon_tech.cfg.
// Without weapon_tech.dll these calls only set an unused dvar, so the script links and runs either way.
//
//   wt_gesture::play( "vm_lh_wave" );                                    // crossfade in, play once, fade out
//   wt_gesture::play( "vm_lh_off", "end=hold" );                         // leave the arm where the anim ends
//   wt_gesture::queue( "vm_lh_phone_loop", "end=loop blend=0.3" );       // after the current one ends
//   wt_gesture::stop( 0.25 );                                            // back to the gun's own anim
// Options (any order): blend=<s> rate=<r> end=out|hold|loop out=<s> mask=left|right|none|<bone>

#namespace wt_gesture;

function play( xanim, options = "" )
{
	SetDvar( "wt_gesture", "play " + xanim + " " + options );
}

function queue( xanim, options = "" )
{
	SetDvar( "wt_gesture", "then " + xanim + " " + options );
}

function stop( blend = 0.2 )
{
	SetDvar( "wt_gesture", "stop blend=" + blend );
}

// Several commands in one call, ';' between them, e.g. "play vm_lh_off end=hold; then vm_lh_wave; then vm_lh_on".
function run( commands )
{
	SetDvar( "wt_gesture", commands );
}
