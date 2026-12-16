/*************************************************
Copyright (C), 2026-2040    , Hang Zhou Chang Chuan Co., Ltd.
文件名:	key_irq_app.c
作  者:	钱锐      版本: V1.0     新建日期: 2026.12.116
描  述: 按键中断输入阻塞式应用程序
备  注:
修改记录:

  1.  日期: 2026.12.16
      作者: 钱锐
      内容:
          1) 此为模板第一个版本；
      版本:V1.0

*************************************************/

#include <stdio.h>
#include <stdlib.h>
#include <fcntl.h>
#include <unistd.h>

#define KEY_NAME   "/dev/key_irp_block"

#define KEY_PRESS       0           //按键按下
#define KEY_RELEASE     1           //按键释放

int main(int argc, char* argv[])
{
    int ret = 0;
    int fd = -1;
    int data = -1;
    int counter = 0;        //计数器

    fd = open(KEY_NAME, O_RDWR);
    if(fd < 0)
    {
        printf("%s: open is failed\n", __func__);
        return -1;
    }

    while(1)
    {
        data = -1;
        if(read(fd, &data, sizeof data) == sizeof data && data == KEY_PRESS)
        {
            ++counter;
            printf("Key is pressed, counter = %d\n", counter);
        }
    }

    close(fd);
    fd = -1;

    return 0;
}

