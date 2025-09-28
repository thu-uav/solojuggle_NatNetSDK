/*********************************************************************
 * \page   MinimalClient.cpp
 * \file   MinimalClient.cpp
 * \brief  The *minimal* amount of code required to connect to Motive and get data.
 * For a more complete example with additional functionality, consult the
 * SampleClient.cpp example in the NatNet SDK
 *********************************************************************/

 /*
Copyright ?2012 NaturalPoint Inc.

Licensed under the Apache License, Version 2.0 (the "License");
you may not use this file except in compliance with the License.
You may obtain a copy of the License at

http://www.apache.org/licenses/LICENSE-2.0

Unless required by applicable law or agreed to in writing, software
distributed under the License is distributed on an "AS IS" BASIS,
WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
See the License for the specific language governing permissions and
limitations under the License. 
*/

// using STL for cross platform sleep
#include <thread>

// NatNet SDK includes
#include "../../include/NatNetTypes.h"
#include "../../include/NatNetCAPI.h"
#include "../../include/NatNetClient.h"


#include <iostream>
#include <iomanip> // jsl 250219
#include <chrono>
#ifdef _WIN32
#include <winsock2.h>
#include <ws2tcpip.h>
#pragma comment(lib, "Ws2_32.lib")
#else
#include <sys/socket.h>
#endif

SOCKET  sockfd1;
sockaddr_in server_addr1,server_addr2;
int i_Frame=0;

void NATNET_CALLCONV DataHandler(sFrameOfMocapData* data, void* pUserData);    // receives data from the server
void PrintData(sFrameOfMocapData* data, NatNetClient* pClient);
void PrintDataDescriptions(sDataDescriptions* pDataDefs);

NatNetClient* g_pClient = nullptr;
sNatNetClientConnectParams g_connectParams;
sServerDescription g_serverDescription;
sDataDescriptions* g_pDataDefs = nullptr;

enum PacketType : int32_t {
    DATA = 0,    // 普通的数据包
    PING = 1,    // PING请求包
    PONG = 2     // PONG回复包
};
struct UnifiedPacket {
    PacketType type;      // 包类型
    double timestamp;     // 时间戳字段 (对于PING/PONG，这是关键)
    double x;             // 坐标x
    double y;             // 坐标y
    double z;             // 坐标z
};
struct DataPacket
{
    double x;
    double y;
    double z;
    double timestamp;
};
static int frameCounter = 0;
// PONG接收线程的函数
void receivePongThread() {
    UnifiedPacket received_packet;
    sockaddr_in from_addr;
    int from_len = sizeof(from_addr);

    // 这个线程在一个循环中不停地尝试接收数据
    while (true) {
        // 注意：这里的sockfd1是您原来的socket
        // 需要确保它是可以接收数据的（通常UDP socket默认即可）
        int bytes_in = recvfrom(sockfd1, reinterpret_cast<char*>(&received_packet), sizeof(received_packet), 0, (sockaddr*)&from_addr, &from_len);

        if (bytes_in > 0 && received_packet.type == PONG) {
            // 接收到PONG包，计算RTT
            double t2 = std::chrono::duration<double>(
                std::chrono::system_clock::now().time_since_epoch()
            ).count();

            double t1 = received_packet.timestamp; // 从包中取出原始发送时间
            double rtt_ms = (t2 - t1) * 1000.0;     // 转换为毫秒

            // -- 新增：识别并打印PONG的来源IP --
            char ip_str[INET_ADDRSTRLEN];
            inet_ntop(AF_INET, &from_addr.sin_addr, ip_str, INET_ADDRSTRLEN);

            // 打印时，附上来源IP，这样就能区分是哪个设备的RTT
            std::cout << "RTT from " << ip_str << ": " << rtt_ms << " ms" << std::endl;
        }
    }
}


/**
 * \brief Minimal client example.
 * 
 * \param argc
 * \param argv
 * \return Returns NatNetTypes Error code.
 */
int main(int argc, char* argv[])
{
    // ====================== 添加的测试代码 ======================
    // 1. 获取当前系统时间点
    auto now = std::chrono::system_clock::now();
    // 2. 计算从Unix纪元(1970-01-01)到当前时间点的时长
    auto duration_since_epoch = now.time_since_epoch();
    // 3. 将时长转换为以秒为单位的 double 类型值
    double timestamp_s = std::chrono::duration<double>(duration_since_epoch).count();
    // 4. 在控制台打印出来进行检查
    std::cout << "==========================================" << std::endl;
    std::cout << "Testing Unix Timestamp at Program Start:" << std::endl;
    // std::fixed 和 std::setprecision(6) 用来确保能显示出小数部分（微秒精度）
    std::cout << std::fixed << std::setprecision(6) << timestamp_s << std::endl;
    std::cout << "==========================================" << std::endl << std::endl;
    // =============================================================

    ErrorCode ret = ErrorCode_OK;

    // Create a NatNet client
    g_pClient = new NatNetClient();
    // Set the Client's frame callback handler
    ret = g_pClient->SetFrameReceivedCallback(DataHandler, g_pClient);	

    // Specify client PC's IP address, Motive PC's IP address, and network connection type
    g_connectParams.localAddress = "192.168.31.10";
    g_connectParams.serverAddress = "192.168.31.10";
    g_connectParams.connectionType = ConnectionType_Multicast;
    //socket part
    const char* server_ip1 = "192.168.31.30";
    const char* server_ip2 = "192.168.31.201";
	int server_port = 50301;

    #ifdef _WIN32
        WSADATA wsaData;
        int iResult = WSAStartup(MAKEWORD(2, 2), &wsaData);
        if (iResult != 0) {
            std::cerr << "WSAStartup failed: " << iResult << std::endl;
            return 1;
        }
    #endif
    // 1. 创建 socket
    sockfd1 = socket(AF_INET, SOCK_DGRAM, 0);
	std::cerr << "sockfd1: " << sockfd1 << std::endl;
    if (sockfd1 == INVALID_SOCKET)
    {
        std::cerr << "Failed to create socket fd1." << WSAGetLastError() << std::endl;
        return -1;
    }

    // 2. 设置服务器地址
    std::memset(&server_addr1, 0, sizeof(server_addr1));
    server_addr1.sin_family = AF_INET;
    server_addr1.sin_port = htons(server_port);
    if (inet_pton(AF_INET, server_ip1, &server_addr1.sin_addr) <= 0)
    {
        std::cerr << "Invalid address/ Address not supported." << std::endl;
        closesocket(sockfd1);
        return -1;
    }
    std::memset(&server_addr2, 0, sizeof(server_addr2));
    server_addr2.sin_family = AF_INET;
    server_addr2.sin_port = htons(server_port);
    if (inet_pton(AF_INET, server_ip2, &server_addr2.sin_addr) <= 0)
    {
        std::cerr << "Invalid address/ Address not supported." << std::endl;
        closesocket(sockfd1);
        return -1;
    }

    std::cout << "UDP Sender: sending to " << server_ip1 << ":" << server_port << " and " << server_ip2 << ":" << server_port << std::endl;

    // Connect to Motive
    ret = g_pClient->Connect(g_connectParams);
    if (ret != ErrorCode_OK)
    {
        // Connection failed
        printf("Unable to connect to server.  Error code: %d. Exiting.\n", ret);
        return 1;
    }
     
    // Get Motive server description
    memset(&g_serverDescription, 0, sizeof(g_serverDescription));
    ret = g_pClient->GetServerDescription(&g_serverDescription);
    if (ret != ErrorCode_OK || !g_serverDescription.HostPresent)
    {
        printf("Unable to get server description. Error Code:%d.  Exiting.\n", ret);
        return 1;
    }
    else
    {
        printf("Connected : %s (ver. %d.%d.%d.%d)\n", g_serverDescription.szHostApp, g_serverDescription.HostAppVersion[0],
            g_serverDescription.HostAppVersion[1], g_serverDescription.HostAppVersion[2], g_serverDescription.HostAppVersion[3]);
    }

    // Get current active asset list from Motive
    ret = g_pClient->GetDataDescriptionList(&g_pDataDefs);
    if (ret != ErrorCode_OK || g_pDataDefs == NULL)
    {
        printf("Error getting asset list.  Error Code:%d  Exiting.\n", ret);
        return 1;
    }
    else
    {
        PrintDataDescriptions(g_pDataDefs);
    }

    printf("\nClient is connected and listening for data...\n");

    // 启动PONG接收线程
    std::thread pong_receiver(receivePongThread);
    pong_receiver.detach(); // 让线程在后台独立运行
    
    // do something on the main app's thread...
    while (true)
    {
        std::this_thread::sleep_for(std::chrono::milliseconds(100));
    }

    // Clean up
    if (g_pClient)
    {
        g_pClient->Disconnect();
        delete g_pClient;
    }
    
    if (g_pDataDefs)
    {
        NatNet_FreeDescriptions(g_pDataDefs);
        g_pDataDefs = NULL;
    }
    closesocket(sockfd1);

    #ifdef _WIN32
        WSACleanup();
    #endif
    return ErrorCode_OK;
}

/**
 * DataHandler called by NatNet on a separate network processing
 * thread whenever a frame of mocap data is available.
 * So at 100 mocap fps, this function should be called ~ every 10ms.
 * \brief DataHandler called by NatNet
 * \param data Input Frame of Mocap data
 * \param pUserData
 * \return 
 */
void NATNET_CALLCONV DataHandler(sFrameOfMocapData* data, void* pUserData)
{
    frameCounter++;
    UnifiedPacket packet;
    //DataPacket packet;
    // 每隔100帧，发送一个PING包
    if (frameCounter % 100 == 0) {
        packet.type = PING;
        // 记录发送PING的精确时间 t1
        packet.timestamp = std::chrono::duration<double>(std::chrono::system_clock::now().time_since_epoch()).count();
        packet.x = 0; packet.y = 0; packet.z = 0; // PING包不需要坐标
        // 发送PING包...
        sendto(sockfd1, reinterpret_cast<const char*>(&packet), sizeof(packet), 0, (sockaddr*)&server_addr1, sizeof(server_addr1));
        sendto(sockfd1, reinterpret_cast<const char*>(&packet), sizeof(packet), 0, (sockaddr*)&server_addr2, sizeof(server_addr2));
    }

    // 其他时候，正常发送DATA包
    NatNetClient* pClient = (NatNetClient*)pUserData;
    for (int i = 0; i < data->nLabeledMarkers; i++)
    {
        if ((data->LabeledMarkers[i].params & 0x10) != 0)
    	{
            packet.type = DATA;
            //packet.timestamp = data->fTimestamp;
            //packet.timestamp = 0; // DATA包可以不使用时间戳
            // 记录发送PING的精确时间 t1
            packet.timestamp = std::chrono::duration<double>(std::chrono::system_clock::now().time_since_epoch()).count();
            packet.x = data->LabeledMarkers[i].x;
            packet.y = data->LabeledMarkers[i].y;
            packet.z = data->LabeledMarkers[i].z;
            //std::cerr << std::setw(5) << std::setfill(' ')<< packet.x << " " << packet.y << " " << packet.z << " " << packet.timestamp << std::endl;
            // 发送数据
            int sent_bytes1 = sendto(sockfd1, reinterpret_cast<const char*>(&packet), sizeof(packet), 0, (sockaddr*)&server_addr1, sizeof(server_addr1));
            int sent_bytes2 = sendto(sockfd1, reinterpret_cast<const char*>(&packet), sizeof(packet), 0, (sockaddr*)&server_addr2, sizeof(server_addr2));
            if (sent_bytes1 < 0)
            {
                //std::cerr << "Failed to send data to server1." << WSAGetLastError() << sent_bytes1 << std::endl;
                break;
            }
            if (sent_bytes2 < 0)
            {
                //std::cerr << "Failed to send data to server2." << WSAGetLastError() << sent_bytes2 << std::endl;
                break;
            }
            //std::cerr << "SendSuccess" << WSAGetLastError() << std::endl;
    	}




    }
    //   for (int i = 0; i < data->nLabeledMarkers; i++)
	//{
 //       bool bUnlabeled;
 //       bUnlabeled = ((data->LabeledMarkers[i].params & 0x10) != 0);
 //       std::cerr << "bUnlabeled: " << bUnlabeled << std::endl;
	//	if (bUnlabeled)
	//	{
 //           sMarker marker = data->LabeledMarkers[i];
	//		packet.x = marker.x;
	//		packet.y = marker.y;
	//		packet.z = marker.z;
	//	}
 //       // 发送数据 (尽量减少打印，降低开销)
 //       int sent_bytes = sendto(sockfd, reinterpret_cast<const char*>(&packet), sizeof(packet), 0,
 //           (sockaddr*)&server_addr, sizeof(server_addr));
 //       if (sent_bytes < 0)
 //       {
 //           std::cerr << "Failed to send data." << WSAGetLastError() << std::endl;
 //           break;
 //       }
	//}
    return;
}

/**
 * \brief Print out the current Motive active assets descriptions.
 * 
 * \param pDataDefs
 */
void PrintDataDescriptions(sDataDescriptions* pDataDefs)
{
    printf("Retrieved %d Data Descriptions:\n", pDataDefs->nDataDescriptions);
    for (int i = 0; i < pDataDefs->nDataDescriptions; i++)
    {
        printf("---------------------------------\n");
        printf("Data Description # %d (type=%d)\n", i, pDataDefs->arrDataDescriptions[i].type);
        if (pDataDefs->arrDataDescriptions[i].type == Descriptor_MarkerSet)
        {
            // MarkerSet
            sMarkerSetDescription* pMS = pDataDefs->arrDataDescriptions[i].Data.MarkerSetDescription;
            printf("MarkerSet Name : %s\n", pMS->szName);
            for (int i = 0; i < pMS->nMarkers; i++)
                printf("%s\n", pMS->szMarkerNames[i]);

        }
        else if (pDataDefs->arrDataDescriptions[i].type == Descriptor_RigidBody)
        {
            // RigidBody
            sRigidBodyDescription* pRB = pDataDefs->arrDataDescriptions[i].Data.RigidBodyDescription;
            printf("RigidBody Name : %s\n", pRB->szName);
            printf("RigidBody ID : %d\n", pRB->ID);
            printf("RigidBody Parent ID : %d\n", pRB->parentID);
            printf("Parent Offset : %3.2f,%3.2f,%3.2f\n", pRB->offsetx, pRB->offsety, pRB->offsetz);

            if (pRB->MarkerPositions != NULL && pRB->MarkerRequiredLabels != NULL)
            {
                for (int markerIdx = 0; markerIdx < pRB->nMarkers; ++markerIdx)
                {
                    const MarkerData& markerPosition = pRB->MarkerPositions[markerIdx];
                    const int markerRequiredLabel = pRB->MarkerRequiredLabels[markerIdx];

                    printf("\tMarker #%d:\n", markerIdx);
                    printf("\t\tPosition: %.2f, %.2f, %.2f\n", markerPosition[0], markerPosition[1], markerPosition[2]);

                    if (markerRequiredLabel != 0)
                    {
                        printf("\t\tRequired active label: %d\n", markerRequiredLabel);
                    }
                }
            }
        }
        else if (pDataDefs->arrDataDescriptions[i].type == Descriptor_Skeleton)
        {
            // Skeleton
            sSkeletonDescription* pSK = pDataDefs->arrDataDescriptions[i].Data.SkeletonDescription;
            printf("Skeleton Name : %s\n", pSK->szName);
            printf("Skeleton ID : %d\n", pSK->skeletonID);
            printf("RigidBody (Bone) Count : %d\n", pSK->nRigidBodies);
            for (int j = 0; j < pSK->nRigidBodies; j++)
            {
                sRigidBodyDescription* pRB = &pSK->RigidBodies[j];
                printf("  RigidBody Name : %s\n", pRB->szName);
                printf("  RigidBody ID : %d\n", pRB->ID);
                printf("  RigidBody Parent ID : %d\n", pRB->parentID);
                printf("  Parent Offset : %3.2f,%3.2f,%3.2f\n", pRB->offsetx, pRB->offsety, pRB->offsetz);
            }
        }
        else if (pDataDefs->arrDataDescriptions[i].type == Descriptor_Asset)
        {
            // Trained Markerset
            sAssetDescription* pAsset = pDataDefs->arrDataDescriptions[i].Data.AssetDescription;
            printf("Trained Markerset Name : %s\n", pAsset->szName);
            printf("Asset ID : %d\n", pAsset->AssetID);

            // Trained Markerset Rigid Bodies
            printf("Trained Markerset RigidBody (Bone) Count : %d\n", pAsset->nRigidBodies);
            for (int j = 0; j < pAsset->nRigidBodies; j++)
            {
                sRigidBodyDescription* pRB = &pAsset->RigidBodies[j];
                printf("  RigidBody Name : %s\n", pRB->szName);
                printf("  RigidBody ID : %d\n", pRB->ID);
                printf("  RigidBody Parent ID : %d\n", pRB->parentID);
                printf("  Parent Offset : %3.2f,%3.2f,%3.2f\n", pRB->offsetx, pRB->offsety, pRB->offsetz);
            }

            // Trained Markerset Markers
            printf("Trained Markerset Marker Count : %d\n", pAsset->nMarkers);
            for (int j = 0; j < pAsset->nMarkers; j++)
            {
                sMarkerDescription marker = pAsset->Markers[j];
                int modelID, markerID;
                NatNet_DecodeID(marker.ID, &modelID, &markerID);
                printf("  Marker Name : %s\n", marker.szName);
                printf("  Marker ID   : %d\n", markerID);
            }
        }
        else if (pDataDefs->arrDataDescriptions[i].type == Descriptor_ForcePlate)
        {
            // Force Plate
            sForcePlateDescription* pFP = pDataDefs->arrDataDescriptions[i].Data.ForcePlateDescription;
            printf("Force Plate ID : %d\n", pFP->ID);
            printf("Force Plate Serial : %s\n", pFP->strSerialNo);
            printf("Force Plate Width : %3.2f\n", pFP->fWidth);
            printf("Force Plate Length : %3.2f\n", pFP->fLength);
            printf("Force Plate Electrical Center Offset (%3.3f, %3.3f, %3.3f)\n", pFP->fOriginX, pFP->fOriginY, pFP->fOriginZ);
            for (int iCorner = 0; iCorner < 4; iCorner++)
                printf("Force Plate Corner %d : (%3.4f, %3.4f, %3.4f)\n", iCorner, pFP->fCorners[iCorner][0], pFP->fCorners[iCorner][1], pFP->fCorners[iCorner][2]);
            printf("Force Plate Type : %d\n", pFP->iPlateType);
            printf("Force Plate Data Type : %d\n", pFP->iChannelDataType);
            printf("Force Plate Channel Count : %d\n", pFP->nChannels);
            for (int iChannel = 0; iChannel < pFP->nChannels; iChannel++)
                printf("\tChannel %d : %s\n", iChannel, pFP->szChannelNames[iChannel]);
        }
        else if (pDataDefs->arrDataDescriptions[i].type == Descriptor_Device)
        {
            // Peripheral Device
            sDeviceDescription* pDevice = pDataDefs->arrDataDescriptions[i].Data.DeviceDescription;
            printf("Device Name : %s\n", pDevice->strName);
            printf("Device Serial : %s\n", pDevice->strSerialNo);
            printf("Device ID : %d\n", pDevice->ID);
            printf("Device Channel Count : %d\n", pDevice->nChannels);
            for (int iChannel = 0; iChannel < pDevice->nChannels; iChannel++)
                printf("\tChannel %d : %s\n", iChannel, pDevice->szChannelNames[iChannel]);
        }
        else if (pDataDefs->arrDataDescriptions[i].type == Descriptor_Camera)
        {
            // Camera
            sCameraDescription* pCamera = pDataDefs->arrDataDescriptions[i].Data.CameraDescription;
            printf("Camera Name : %s\n", pCamera->strName);
            printf("Camera Position (%3.2f, %3.2f, %3.2f)\n", pCamera->x, pCamera->y, pCamera->z);
            printf("Camera Orientation (%3.2f, %3.2f, %3.2f, %3.2f)\n", pCamera->qx, pCamera->qy, pCamera->qz, pCamera->qw);
        }
        else
        {
            // Unknown
            printf("Unknown data type.\n");
        }
    }
}

/**
 * \brief Print out a single frame of mocap data.
 * 
 * \param data
 * \param pClient
 */
void PrintData(sFrameOfMocapData* data, NatNetClient* pClient)
{
    printf("\n=====================  New Packet Arrived  =============================\n");
    printf("FrameID : %d\n", data->iFrame);
    printf("Timestamp : %3.2lf\n", data->fTimestamp);
    
    // Rigid Bodies
    printf("------------------------\n");
    printf("Rigid Bodies [ Count = %d ]\n", data->nRigidBodies);
    for (int i = 0; i < data->nRigidBodies; i++)
    {
        // params
        bool bTrackingValid = data->RigidBodies[i].params & 0x01;
        int streamingID = data->RigidBodies[i].ID;
        printf("[ID=%d  Error=%3.4f  Tracked=%d]\n", streamingID, data->RigidBodies[i].MeanError, bTrackingValid);
        printf("\tx\ty\tz\tqx\tqy\tqz\tqw\n");
        printf("\t%3.2f\t%3.2f\t%3.2f\t%3.2f\t%3.2f\t%3.2f\t%3.2f\n",
            data->RigidBodies[i].x,
            data->RigidBodies[i].y,
            data->RigidBodies[i].z,
            data->RigidBodies[i].qx,
            data->RigidBodies[i].qy,
            data->RigidBodies[i].qz,
            data->RigidBodies[i].qw);
    }

    // Skeletons
    printf("------------------------\n");
    printf("Skeletons [ Count = %d ]\n", data->nSkeletons);
    for (int i = 0; i < data->nSkeletons; i++)
    {
        sSkeletonData skData = data->Skeletons[i];
        printf("Skeleton [ID=%d  Bone count=%d]\n", skData.skeletonID, skData.nRigidBodies);
        for (int j = 0; j < skData.nRigidBodies; j++)
        {
            sRigidBodyData rbData = skData.RigidBodyData[j];
            printf("Bone %d\t%3.2f\t%3.2f\t%3.2f\t%3.2f\t%3.2f\t%3.2f\t%3.2f\n",
                rbData.ID, rbData.x, rbData.y, rbData.z, rbData.qx, rbData.qy, rbData.qz, rbData.qw);
        }
    }

    // Trained Markerset Data (Motive 3.1 / NatNet 4.1 and later)
    printf("------------------------\n");
    printf("Assets [Count=%d]\n", data->nAssets);
    for (int i = 0; i < data->nAssets; i++)
    {
        sAssetData asset = data->Assets[i];
        printf("Trained Markerset [ID=%d  Bone count=%d   Marker count=%d]\n",
            asset.assetID, asset.nRigidBodies, asset.nMarkers);

        // Trained Markerset Rigid Bodies
        for (int j = 0; j < asset.nRigidBodies; j++)
        {
            // note : Trained markerset ids are of the form:
            // parent markerset ID  : high word (upper 16 bits of int)
            // rigid body id        : low word  (lower 16 bits of int)
            int assetID, rigidBodyID;
            sRigidBodyData rbData = asset.RigidBodyData[j];
            NatNet_DecodeID(rbData.ID, &assetID, &rigidBodyID);
            printf("Bone %d\t%3.2f\t%3.2f\t%3.2f\t%3.2f\t%3.2f\t%3.2f\t%3.2f\n",
                rigidBodyID, rbData.x, rbData.y, rbData.z, rbData.qx, rbData.qy, rbData.qz, rbData.qw);
        }

        // Trained Markerset markers
        for (int j = 0; j < asset.nMarkers; j++)
        {
            sMarker marker = asset.MarkerData[j];
            int assetID, markerID;
            NatNet_DecodeID(marker.ID, &assetID, &markerID);
            printf("Marker [AssetID=%d, MarkerID=%d] [size=%3.2f] [pos=%3.2f,%3.2f,%3.2f] [residual(mm)=%.4f]\n",
                assetID, markerID, marker.size, marker.x, marker.y, marker.z, marker.residual * 1000.0f);
        }
    }

    // Labeled markers - this includes all markers (Active, Passive, and 'unlabeled' (markers with no asset but a PointCloud ID)
    bool bUnlabeled;    // marker is 'unlabeled', but has a point cloud ID that matches Motive PointCloud ID (In Motive 3D View)
    bool bActiveMarker; // marker is an actively labeled LED marker
    printf("------------------------\n");
    printf("Markers [ Count = %d ]\n", data->nLabeledMarkers);
    for (int i = 0; i < data->nLabeledMarkers; i++)
    {
        bUnlabeled = ((data->LabeledMarkers[i].params & 0x10) != 0);
        bActiveMarker = ((data->LabeledMarkers[i].params & 0x20) != 0);
        sMarker marker = data->LabeledMarkers[i];
        int modelID, markerID;
        NatNet_DecodeID(marker.ID, &modelID, &markerID);
        char szMarkerType[512];
        if (bActiveMarker)
            strcpy_s(szMarkerType, "Active");
        else if (bUnlabeled)
            strcpy_s(szMarkerType, "Unlabeled");
        else
            strcpy_s(szMarkerType, "Labeled");
        printf("%s Marker [ModelID=%d, MarkerID=%d] [size=%3.2f] [pos=%3.2f,%3.2f,%3.2f]\n",
            szMarkerType, modelID, markerID, marker.size, marker.x, marker.y, marker.z);
    }

    // Force plates
    printf("------------------------\n");
    printf("Force Plates [ Count = %d ]\n", data->nForcePlates);
    for (int iPlate = 0; iPlate < data->nForcePlates; iPlate++)
    {
        printf("Force Plate %d\n", data->ForcePlates[iPlate].ID);
        for (int iChannel = 0; iChannel < data->ForcePlates[iPlate].nChannels; iChannel++)
        {
            printf("\tChannel %d:\t", iChannel);
            if (data->ForcePlates[iPlate].ChannelData[iChannel].nFrames == 0)
            {
                printf("\tEmpty Frame\n");
            }
            for (int iSample = 0; iSample < data->ForcePlates[iPlate].ChannelData[iChannel].nFrames; iSample++)
                printf("%3.2f\t", data->ForcePlates[iPlate].ChannelData[iChannel].Values[iSample]);
            printf("\n");
        }
    }

    // Peripheral Devices (e.g. NIDAQ, Glove, EMG)
    printf("------------------------\n");
    printf("Devices [ Count = %d ]\n", data->nDevices);
    for (int iDevice = 0; iDevice < data->nDevices; iDevice++)
    {
        printf("Device %d\n", data->Devices[iDevice].ID);
        for (int iChannel = 0; iChannel < data->Devices[iDevice].nChannels; iChannel++)
        {
            printf("\tChannel %d:\t", iChannel);
            if (data->Devices[iDevice].ChannelData[iChannel].nFrames == 0)
            {
                printf("\tEmpty Frame\n");
            }
            for (int iSample = 0; iSample < data->Devices[iDevice].ChannelData[iChannel].nFrames; iSample++)
                printf("%3.2f\t", data->Devices[iDevice].ChannelData[iChannel].Values[iSample]);
            printf("\n");
        }
    }
}
