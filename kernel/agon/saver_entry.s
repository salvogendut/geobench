        .module saver_entry
        .globl _saver_init,_saver_step
        .area _CODE
        jp _saver_init
        jp _saver_step
