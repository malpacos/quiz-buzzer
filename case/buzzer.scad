// Quiz buzzer: 54 mm button on a single MX keyboard switch.
// nRF52840 SuperMini (nice!nano clone) + 301230 LiPo inside.
// All dimensions in mm. z = 0 is the table side of the bottom cover.
//
// Render one part:  openscad -D 'part="cap"' -o cap.stl buzzer.scad

/* [What to show] */
part = "assembly"; // [assembly, section, cap, body, body_satellite, cover, cover_satellite, clamp, interference]
// Cap position in the assembly views (0 = released)
press = 0; // [0:0.1:3.4]
// Which collision check to show for part = interference
check = 1; // [1:6]

/* [Button] */
cap_d        = 54;    // visible button diameter
cap_top      = 2.4;
cap_wall     = 1.8;
cap_gap      = 0.4;   // radial gap between cap and body; increase if it rubs
cap_travel   = 3.4;   // cap lands on the body here, before the switch (4.0) bottoms out
stem_w       = 4.15;  // MX cross slot length; tune for your printer
stem_t       = 1.35;  // MX cross slot thickness; tune for your printer

/* [Switch] */
mx_hole      = 14.0;  // use 14.1 if your printer makes tight holes
mx_plate     = 1.5;

/* [Controller: measure yours] */
pcb_w        = 18.0;
pcb_l        = 33.4;
pcb_t        = 1.6;
pcb_slack    = 0.15;  // per side

/* [Battery 301230: 3.0 x 12 x 30] */
bat_t        = 3.0;
bat_w        = 12.0;
bat_l        = 30.0;

/* [External button cable] */
cable_hole   = true;
cable_w      = 6.0;
cable_h      = 4.2;

/* [Screws] */
m25_pilot    = 2.1;   // M2.5 thread-forming into plastic
m25_clear    = 2.8;
m25_head_d   = 5.4;
m25_head_h   = 2.0;
m2_pilot     = 1.7;
m2_clear     = 2.3;

/* [Hidden] */
$fn  = 96;
eps  = 0.01;

floor_t  = 2.4;
body_ir  = cap_d/2 + cap_gap;
body_or  = body_ir + 2.6;

// electronics stack
bat_room = bat_t + 0.8;               // room for swelling
pcb_z    = floor_t + bat_room + 0.2;  // underside of the PCB
pcb_top  = pcb_z + pcb_t;
pcb_y0   = -24;                       // USB edge of the PCB
pcb_y1   = pcb_y0 + pcb_l;
pcb_hw   = pcb_w/2 + pcb_slack;       // half pocket width
usb_z    = pcb_top + 1.6;             // USB-C connector centre

// clamp
clamp_y  = -13.5;
clamp_w  = 5;
clamp_t  = 2.4;
clamp_gap= 2.2;                       // over the components
clamp_z  = pcb_top + clamp_gap;
hook_x0  = -14.6;
hook_x1  = -11.2;
m2_x     = 14.2;

// body
deck_t   = 1.8;
deck_z   = 15.2;                      // floor of the channel the skirt runs in
plate_z  = 24;                        // top of the switch plate
turret_or= cap_d/2 - cap_wall - 0.6;
turret_ir= turret_or - 1.8;
plate_t  = 3;

// cap
ceil_z   = plate_z + 11.1;
cap_z    = ceil_z + cap_top;
skirt_z  = deck_z + cap_travel;
rim_z    = cap_z - cap_travel - 0.9;

// cover screws
scr_x    = 21.5;
pad_z    = 4.0;
boss_r   = 3.2;

module cyl(r, z0, z1) translate([0,0,z0]) cylinder(r=r, h=z1-z0);
module box(x0,x1,y0,y1,z0,z1) translate([x0,y0,z0]) cube([x1-x0,y1-y0,z1-z0]);
module ring(ro, ri, z0, z1) difference() { cyl(ro,z0,z1); cyl(ri,z0-1,z1+1); }
module rounded_slot(w, h, r, len) // along y, centred in x/z
    rotate([90,0,0]) linear_extrude(len, center=true)
        offset(r) square([w-2*r, h-2*r], center=true);

// ---------------------------------------------------------------- cap
module cap() {
    difference() {
        union() {
            // top with a comfortable 45-degree-ish edge
            hull() {
                cyl(cap_d/2,       ceil_z, cap_z-1.6);
                cyl(cap_d/2 - 0.5, ceil_z, cap_z-0.6);
                cyl(cap_d/2 - 1.6, ceil_z, cap_z);
            }
            ring(cap_d/2, cap_d/2 - cap_wall, skirt_z, ceil_z+eps);
            // stem post; stays slim where it dives into the switch housing
            cyl(2.75, plate_z+6.7, ceil_z+eps);
            translate([0,0,ceil_z-0.9]) cylinder(r1=2.75, r2=4, h=0.9+eps);
            // stiffening ribs, outside of the switch housing
            intersection() {
                cyl(cap_d/2-1, ceil_z-4, ceil_z+eps);
                difference() {
                    for (a=[0:45:135]) rotate(a) box(-30,30,-0.8,0.8, ceil_z-4, ceil_z+eps);
                    cyl(12, 0, 99);
                }
            }
        }
        // MX cross with a small lead-in
        for (a=[0,90]) rotate(a) {
            box(-stem_w/2,stem_w/2,-stem_t/2,stem_t/2, plate_z, plate_z+10.4);
            hull() {
                box(-stem_w/2,stem_w/2,-stem_t/2,stem_t/2, plate_z+6.69, plate_z+7.0);
                box(-stem_w/2-.2,stem_w/2+.2,-stem_t/2-.2,stem_t/2+.2, plate_z+6.6, plate_z+6.7);
            }
        }
    }
}

// ---------------------------------------------------------------- body
module body(usb=true) {
    difference() {
        union() {
            ring(body_or, body_ir, floor_t, rim_z);
            ring(body_ir+eps, turret_ir, deck_z-deck_t, deck_z);
            ring(turret_or, turret_ir, deck_z-deck_t, plate_z);
            cyl(turret_or, plate_z-plate_t, plate_z);
            // cover screw bosses, tied to the wall
            for (s=[-1,1]) scale([s,1,1]) {
                translate([scr_x,0,0]) cyl(boss_r, pad_z+0.1, plate_z-eps);
                intersection() {
                    box(scr_x, body_ir+0.5, -1.2,1.2, 5, deck_z-eps);
                    cyl(body_ir+0.5, 0, 99);
                }
            }
        }
        // the boss must not stick out of the turret into the skirt channel
        difference() { ring(body_ir, turret_or, deck_z, rim_z+1); }
        // soften the rim
        translate([0,0,rim_z-0.8]) difference() {
            cylinder(r=body_or+1,h=1);
            translate([0,0,-eps]) cylinder(r1=body_or,r2=body_or-0.8,h=0.8+eps);
        }
        translate([0,0,rim_z-0.6]) cylinder(r1=body_ir,r2=body_ir+0.6,h=0.6+eps);
        // switch
        box(-mx_hole/2,mx_hole/2,-mx_hole/2,mx_hole/2, plate_z-plate_t-1, plate_z+1);
        box(-8.5,8.5,-8.5,8.5, plate_z-plate_t-1, plate_z-mx_plate);
        // screws
        for (s=[-1,1]) translate([s*scr_x,0,0]) {
            cyl(m25_pilot/2, 0, pad_z+8);
            translate([0,0,pad_z]) cylinder(d1=m25_pilot+0.9, d2=m25_pilot, h=0.7);
        }
        // USB-C, wide enough for the plug's moulding
        if (usb) translate([0,-body_or+1,usb_z]) rounded_slot(13, 7.4, 2.5, 8);
        // cable notch: lay the soldered cable in, the cover closes it
        if (cable_hole) box(-cable_w/2,cable_w/2, 20,40, 0, floor_t+cable_h);
    }
}

// ---------------------------------------------------------------- cover
module cover(electronics=true) {
    difference() {
        union() {
            translate([0,0,0]) cylinder(r1=body_or-0.6, r2=body_or, h=0.6);
            cyl(body_or, 0.6-eps, floor_t);
            // locating lip
            difference() {
                ring(body_ir-0.2, body_ir-1.6, floor_t-eps, floor_t+2);
                if (electronics) box(-10.5,10.5,-40,0, 0, 20);
                if (cable_hole)  box(-cable_w/2-.5,cable_w/2+.5,0,40, 0, 20);
            }
            for (s=[-1,1]) translate([s*scr_x,0,0]) cyl(4.4, floor_t-eps, pad_z);
            if (electronics) cradle();
            if (cable_hole) translate([0, electronics ? 17 : 12, 0]) zip_anchor();
        }
        for (s=[-1,1]) translate([s*scr_x,0,0]) {
            cyl(m25_clear/2, -1, 20);
            cyl(m25_head_d/2, -1, m25_head_h);
        }
        // self-adhesive 8 mm rubber feet
        for (a=[45:90:315]) rotate(a) translate([22,0,0]) cyl(4.2, -1, 0.7);
    }
}

module zip_anchor() // zip tie (up to 3 mm wide) passes under the bridge
    difference() {
        box(-4.5,4.5,-2.5,2.5, floor_t-eps, floor_t+3.2);
        box(-3,3,-3,3, floor_t, floor_t+1.8);
    }

module cradle() {
    z0 = floor_t-eps;
    // corner supports under the PCB (no solder joints there)
    for (s=[-1,1]) scale([s,1,1]) {
        box(6.6, 8.6, pcb_y0+0.1, pcb_y0+2.4, z0, pcb_z);
        box(6.6, pcb_hw+1.4, pcb_y1-0.9, pcb_y1+1.4, z0, pcb_z);
        // stops: USB end and far end
        box(6.6, 8.6, pcb_y0-1.35, pcb_y0-0.15, z0, pcb_top);
        box(6.6, pcb_hw+1.4, pcb_y1+0.15, pcb_y1+1.4, z0, pcb_top);
        // side walls, open where the clamp presses
        box(pcb_hw, pcb_hw+1.4, pcb_y0+3, clamp_y-clamp_w/2-0.5, z0, pcb_top);
        box(pcb_hw, pcb_hw+1.4, clamp_y+clamp_w/2+0.5, pcb_y1+1.4, z0, pcb_top);
        // support right below the clamp feet
        box(8.35, pcb_hw+1.4, clamp_y-1.8, clamp_y+1.8, z0, pcb_z);
        // battery side fences, kept below the solder joints
        box(bat_w/2+0.35, bat_w/2+1.35, pcb_y0+3, pcb_y1-2, z0, floor_t+2);
    }
    // battery end fence; the leads leave beside it
    box(-3,3, pcb_y0+bat_l+1.8, pcb_y0+bat_l+2.8, z0, floor_t+2);
    // hook for the clamp tongue
    difference() {
        intersection() { // corner trimmed to pass inside the body's deck
            box(hook_x0,hook_x1, clamp_y-4.4, clamp_y+4.4, z0, clamp_z+clamp_t+2);
            cyl(turret_ir-0.6, 0, 99);
        }
        box(hook_x0-1,hook_x1+1, clamp_y-clamp_w/2-0.25, clamp_y+clamp_w/2+0.25,
            clamp_z-0.7, clamp_z+clamp_t+0.2);
    }
    // M2 post, 0.8 lower than nominal so the clamp always preloads the PCB
    difference() {
        translate([m2_x,clamp_y,0]) union() {
            cyl(2.9, z0, clamp_z-0.8);
            translate([0,0,z0]) cylinder(r1=3.9,r2=2.9,h=1.5);
        }
        translate([m2_x,clamp_y,0]) cyl(m2_pilot/2, clamp_z-0.8-7.5, 20);
    }
}

// ---------------------------------------------------------------- clamp
module clamp() difference() {
    union() {
        box(hook_x0+0.4, m2_x, clamp_y-clamp_w/2, clamp_y+clamp_w/2, clamp_z, clamp_z+clamp_t);
        translate([m2_x,clamp_y,0]) cyl(2.9, clamp_z, clamp_z+clamp_t);
        for (s=[-1,1]) scale([s,1,1]) // press on the bare 0.7 mm at the PCB edge only
            box(8.3, 10.4, clamp_y-clamp_w/2, clamp_y+clamp_w/2, pcb_top, clamp_z+eps);
    }
    translate([m2_x,clamp_y,0]) cyl(m2_clear/2, 0, 30);
}

// ---------------------------------------------------------------- mock-ups
module mock_electronics() {
    color("#2d6cdf") box(-pcb_w/2,pcb_w/2,pcb_y0,pcb_y1,pcb_z+eps,pcb_top-eps);
    color("silver") box(-4.5,4.5,pcb_y0-0.9,pcb_y0+6.5,pcb_top,pcb_top+3.2);
    color("#333") box(-6,6,pcb_y0+8,pcb_y1-3,pcb_top,pcb_top+1.3);
    color("gold") box(-bat_w/2,bat_w/2,pcb_y0+1,pcb_y0+1+bat_l,floor_t+eps,floor_t+bat_t);
    color("silver") translate([m2_x,clamp_y,0]) cyl(1.9, clamp_z+clamp_t+eps, clamp_z+clamp_t+1.6);
}
module mock_switch() color("#444") {
    box(-6.95,6.95,-6.95,6.95, plate_z-5, plate_z+eps);
    box(-7.8,7.8,-7.8,7.8, plate_z+eps, plate_z+1);
    difference() {
        hull() { box(-7.8,7.8,-7.8,7.8,plate_z+1,plate_z+1.1); box(-5.5,5.5,-5.5,5.5,plate_z+6.5,plate_z+6.6); }
        cyl(3.6, plate_z+2, 99);
    }
    cyl(2, plate_z-8.3, plate_z-4.9);
    box(-4.4,3.2,-6.2,-2, plate_z-8.3, plate_z-4.9);
}
module mock_screws() for (s=[-1,1]) translate([s*scr_x,0,0]) {
    cyl(2.5, 0.1, m25_head_h-eps); cyl(1.0, m25_head_h-eps, m25_head_h+8);
}

module assembly() {
    color("#e23b3b") translate([0,0,-press]) cap();
    color("#f1f1ee") body();
    color("#55585e") cover();
    color("#f0a020") clamp();
    mock_electronics();
    mock_switch();
}

// Each check must be empty: case/build.sh runs them as a collision test.
module interference(n) {
    if (n==1) for (p=[0,cap_travel-0.05]) // cap released and pressed
        intersection() { translate([0,0,-p]) cap(); union() { body(); mock_switch(); } }
    if (n==2) intersection() { translate([0,0,eps/2]) body();  union() { cover(); clamp(); mock_electronics(); mock_switch(); mock_screws(); } }
    if (n==3) intersection() { cover(); union() { clamp(); mock_electronics(); mock_switch(); mock_screws(); } }
    if (n==4) {
        intersection() { clamp(); union() { mock_electronics(); mock_switch(); } }
        intersection() { mock_switch(); mock_electronics(); }
    }
    if (n==5) for (d=[2:3:14]) // cover with electronics slides in from below
        intersection() { body(); translate([0,0,-d]) union() { cover(); clamp(); mock_electronics(); } }
    if (n==6) {
        intersection() { translate([0,0,eps/2]) body(false); union() { cover(false); mock_screws(); } }
        intersection() { cover(false); mock_switch(); }
    }
}

// ---------------------------------------------------------------- output, in print orientation
if (part=="assembly") assembly();
else if (part=="section") difference() { assembly(); box(0,99,-99,99,-9,99); }
else if (part=="interference") interference(check);
else if (part=="cap")   translate([0,0,cap_z]) rotate([180,0,0]) cap();
else if (part=="body")  translate([0,0,rim_z]) rotate([180,0,0]) body(true);
else if (part=="body_satellite") translate([0,0,rim_z]) rotate([180,0,0]) body(false);
else if (part=="cover") cover(true);
else if (part=="cover_satellite") cover(false);
else if (part=="clamp") translate([0,0,clamp_z+clamp_t]) rotate([180,0,0]) clamp();
